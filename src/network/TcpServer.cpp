#include "TcpServer.h"

#include <QDebug>
#include <QHostAddress>
#include <QTcpSocket>
#include <QTimer>

using namespace LockerProtocol;

namespace {
constexpr int MaxConnections = 16;
constexpr int RegistrationDeadlineMs = 5000;
constexpr int RecentSessionLimit = 64;
}

TcpServer::TcpServer(QObject *parent)
    : QObject(parent)
{
    listener.setMaxPendingConnections(MaxConnections);
    connect(&listener, &QTcpServer::newConnection, this, &TcpServer::acceptConnections);
    connect(&listener, &QTcpServer::acceptError, this, [this] {
        qWarning().noquote() << tr("TCP 接收连接失败：%1").arg(listener.errorString());
    });
}

TcpServer::~TcpServer()
{
    blockSignals(true);
    stop();
}

bool TcpServer::start(quint16 port)
{
    if (listener.isListening())
        return true;

    // 默认仅开放 IPv4 回环地址。监听失败时由 UI 显示原因与原端口。
    if (!listener.listen(QHostAddress::LocalHost, port))
        return false;
    emit listeningChanged();
    return true;
}

void TcpServer::stop()
{
    if (!listener.isListening())
        return;

    listener.close();
    const auto sockets = sessions.keys();
    for (auto *socket : sockets) {
        if (sessions.contains(socket)) {
            socket->abort();
            if (sessions.contains(socket))
                removeSocket(socket);
        }
    }
    while (auto *pending = listener.nextPendingConnection()) {
        pending->abort();
        pending->deleteLater();
    }
    emit listeningChanged();
}

void TcpServer::disconnectDevice(const QString &deviceId, const QUuid &sessionId)
{
    auto *socket = registered.value(deviceId);
    const auto it = sessions.constFind(socket);
    if (it != sessions.cend() && it->sessionId == sessionId)
        socket->abort();
}

QUuid TcpServer::deviceSession(const QString &deviceId) const
{
    const auto it = sessions.constFind(registered.value(deviceId));
    return it == sessions.cend() ? QUuid{} : it->sessionId;
}

bool TcpServer::canControl(const QString &deviceId, const QUuid &sessionId) const
{
    const auto it = sessions.constFind(registered.value(deviceId));
    return it != sessions.cend() && it->sessionId == sessionId && it->controlEnabled;
}

void TcpServer::enableControl(const QString &deviceId, const QUuid &sessionId)
{
    auto it = sessions.find(registered.value(deviceId));
    if (it != sessions.end() && it->sessionId == sessionId)
        it->controlEnabled = true;
}

bool TcpServer::sendCommand(const QString &deviceId, const QUuid &sessionId, const QUuid &requestId,
                            const QJsonObject &payload)
{
    auto *socket = registered.value(deviceId);
    auto it = sessions.find(socket);
    if (it == sessions.end() || it->sessionId != sessionId || !it->controlEnabled ||
        socket->state() != QAbstractSocket::ConnectedState)
        return false;

    const Message message{Type::Command, deviceId, sessionId, it->nextOutgoing,
                          QDateTime::currentDateTimeUtc(), requestId, payload};
    LockerProtocol::Error error;
    const auto bytes = encode(message, error);
    if (bytes.isEmpty() || socket->write(bytes) != bytes.size()) {
        emit frameObserved(true, message, bytes.isEmpty() ? error.detail : tr("写入 TCP 套接字失败"));
        return false;
    }

    ++it->nextOutgoing;
    emit frameObserved(true, message, {});
    return true;
}

void TcpServer::acceptConnections()
{
    while (auto *socket = listener.nextPendingConnection()) {
        if (sessions.size() >= MaxConnections) {
            qWarning() << "TCP connection limit reached";
            socket->abort();
            socket->deleteLater();
            continue;
        }
        sessions.insert(socket, Session{});
        socket->setReadBufferSize(MaxFrameBytes + 2);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readSocket(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] { removeSocket(socket); });
        QTimer::singleShot(RegistrationDeadlineMs, socket, [this, socket] {
            const auto it = sessions.constFind(socket);
            if (it != sessions.cend() && it->deviceId.isEmpty()) {
                qWarning() << "TCP registration timed out";
                emit frameRejected({}, {}, tr("注册超时"));
                socket->abort();
            }
        });
        readSocket(socket);
    }
}

void TcpServer::readSocket(QTcpSocket *socket)
{
    while (sessions.contains(socket) && socket->state() == QAbstractSocket::ConnectedState
           && socket->bytesAvailable() > 0) {
        const auto frames = sessions[socket].decoder.feed(socket->read(MaxFrameBytes + 2));
        for (const auto &frame : frames) {
            if (!sessions.contains(socket) || socket->state() != QAbstractSocket::ConnectedState)
                return;
            if (frame.message) {
                handleMessage(socket, *frame.message);
                continue;
            }

            // 错误文本由解析器生成，不拼接原始报文。
            qWarning().noquote() << "TCP frame rejected:" << frame.error.detail;
            const auto &session = sessions[socket];
            emit frameRejected(session.deviceId, session.sessionId, frame.error.detail);
            if (frame.error.code == ErrorCode::FrameTooLong || sessions[socket].deviceId.isEmpty()) {
                socket->abort();
                return;
            }
        }
    }
}

void TcpServer::handleMessage(QTcpSocket *socket, const Message &message)
{
    auto &session = sessions[socket];
    if (session.deviceId.isEmpty()) {
        if (message.type != Type::Register) {
            qWarning() << "TCP registration required";
            emit frameObserved(false, message, tr("设备必须先注册"));
            socket->abort();
            return;
        }
        registerDevice(socket, message);
        return;
    }

    if (message.deviceId != session.deviceId || message.sessionId != session.sessionId) {
        qWarning() << "TCP frame session mismatch";
        emit frameObserved(false, message, tr("柜机或会话不匹配"));
        return;
    }
    if (message.sequence <= session.lastSequence) {
        qWarning() << "TCP duplicate or old sequence";
        emit frameObserved(false, message, tr("报文序号重复或过期"));
        return;
    }

    // 来自设备的会话只接收上报与 ACK，主端方向的消息不能推进序号。
    switch (message.type) {
    case Type::Heartbeat:
    case Type::Snapshot:
    case Type::State:
    case Type::Ack:
    case Type::Event:
        session.lastSequence = message.sequence;
        emit frameObserved(false, message, {});
        emit messageReceived(message);
        break;
    default:
        qWarning() << "TCP invalid message direction or duplicate registration";
        emit frameObserved(false, message, tr("报文方向错误或重复注册"));
        break;
    }
}

void TcpServer::registerDevice(QTcpSocket *socket, const Message &message)
{
    QString rejection;
    if (message.sequence != 1)
        rejection = QStringLiteral("INVALID_SEQUENCE");
    else if (registered.contains(message.deviceId))
        rejection = QStringLiteral("DEVICE_BUSY");
    else if (recentSessions.value(message.deviceId).contains(message.sessionId))
        rejection = QStringLiteral("SESSION_REUSED");
    emit frameObserved(false, message, rejection);

    const bool accepted = rejection.isEmpty();
    QJsonObject payload{{"ok", accepted}};
    if (!accepted)
        payload.insert("error", rejection);
    const Message reply{Type::RegisterAck, message.deviceId, message.sessionId, 1,
                        QDateTime::currentDateTimeUtc(), std::nullopt, payload};
    Error error;
    const auto bytes = encode(reply, error);
    if (bytes.isEmpty() || socket->write(bytes) != bytes.size()) {
        qWarning() << "TCP failed to write registration response";
        emit frameObserved(true, reply, bytes.isEmpty() ? error.detail : tr("写入 TCP 套接字失败"));
        socket->abort();
        return;
    }
    emit frameObserved(true, reply, rejection);

    if (!accepted) {
        qWarning().noquote() << "TCP registration rejected:" << rejection;
        socket->disconnectFromHost();
        return;
    }

    auto &session = sessions[socket];
    session.deviceId = message.deviceId;
    session.sessionId = message.sessionId;
    session.lastSequence = message.sequence;
    registered.insert(message.deviceId, socket);
    auto &history = recentSessions[message.deviceId];
    if (history.size() == RecentSessionLimit)
        history.dequeue();
    history.enqueue(message.sessionId);
    emit deviceRegistered(message.deviceId, message.sessionId);
}

void TcpServer::removeSocket(QTcpSocket *socket)
{
    auto it = sessions.find(socket);
    if (it == sessions.end())
        return;

    const auto deviceId = it->deviceId;
    const auto sessionId = it->sessionId;
    sessions.erase(it);
    socket->deleteLater();
    if (!deviceId.isEmpty()) {
        registered.remove(deviceId);
        emit deviceDisconnected(deviceId, sessionId);
    }
}
