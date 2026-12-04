#include "CabinetSession.h"

#include <utility>

using namespace LockerProtocol;

CabinetSession::CabinetSession(QString id, QString name, QObject *parent)
    : QObject(parent), id(std::move(id)), name(std::move(name)), statusText(tr("已断开"))
{
    uptime.start();
    socket.setReadBufferSize(MaxFrameBytes + 2);
    retry.setSingleShot(true);
    attemptTimeout.setSingleShot(true);
    heartbeat.setInterval(3000);

    connect(&retry, &QTimer::timeout, this, &CabinetSession::beginConnection);
    connect(&attemptTimeout, &QTimer::timeout, this, [this] {
        emit activity(tr("%1 连接或注册超时").arg(this->id));
        socket.abort();
        scheduleRetry();
    });
    connect(&heartbeat, &QTimer::timeout, this, &CabinetSession::sendHeartbeat);
    connect(&socket, &QTcpSocket::connected, this, [this] {
        report(tr("等待注册应答"));
        send(Type::Register, {{"name", this->name}, {"locker_count", lockers.size()}});
    });
    connect(&socket, &QTcpSocket::stateChanged, this, [this](QAbstractSocket::SocketState state) {
        if (state == QAbstractSocket::UnconnectedState)
            scheduleRetry();
    });
    connect(&socket, &QTcpSocket::errorOccurred, this, [this] {
        if (requested)
            emit activity(tr("%1 网络错误：%2").arg(this->id, socket.errorString()));
    });
    connect(&socket, &QTcpSocket::readyRead, this, &CabinetSession::receive);
}

CabinetSession::~CabinetSession()
{
    socket.disconnect(this);
    socket.abort();
}

void CabinetSession::start(const QString &address, quint16 endpoint)
{
    if (requested)
        return;
    requested = true;
    host = address;
    port = endpoint;
    retrySeconds = 1;
    beginConnection();
}

void CabinetSession::stop()
{
    if (!requested)
        return;
    requested = false;
    registered = false;
    heartbeatPaused = false;
    retry.stop();
    attemptTimeout.stop();
    heartbeat.stop();
    socket.abort();
    report(tr("已断开"));
}

void CabinetSession::beginConnection()
{
    if (!requested)
        return;
    // 每次连接都启动新的会话并清空上一连接的半包和序号。
    decoder = FrameDecoder{};
    sessionId = QUuid::createUuid();
    nextSequence = 1;
    registered = false;
    report(tr("连接中"));
    attemptTimeout.start(5000);
    socket.connectToHost(host, port);
}

void CabinetSession::scheduleRetry()
{
    heartbeat.stop();
    attemptTimeout.stop();
    registered = false;
    if (!requested || retry.isActive())
        return;

    const int wait = retrySeconds;
    retrySeconds = qMin(wait * 2, 8);
    retry.start(wait * 1000);
    report(tr("%1 秒后重连").arg(wait));
}

void CabinetSession::receive()
{
    const auto results = decoder.feed(socket.readAll());
    for (const auto &result : results) {
        if (!requested || socket.state() != QAbstractSocket::ConnectedState)
            return;
        if (!result.message) {
            emit activity(tr("%1 报文被拒绝：%2").arg(id, result.error.detail));
            if (result.error.code == ErrorCode::FrameTooLong) {
                socket.abort();
                scheduleRetry();
                return;
            }
            continue;
        }

        const auto &message = *result.message;
        if (!registered && message.type == Type::RegisterAck && message.deviceId == id &&
            message.sessionId == sessionId && message.sequence == 1) {
            handleRegistration(message);
        }
    }
}

void CabinetSession::handleRegistration(const Message &message)
{
    if (!message.payload.value("ok").toBool()) {
        // 仅显示经过长度限制的远端拒绝原因。
        emit activity(tr("%1 注册被拒绝：%2").arg(id, message.payload.value("error").toString().left(120)));
        socket.abort();
        scheduleRetry();
        return;
    }

    registered = true;
    attemptTimeout.stop();
    retrySeconds = 1;
    report(tr("已注册"));
    if (send(Type::Snapshot, {{"lockers", lockers}})) {
        sendHeartbeat();
        if (registered)
            heartbeat.start();
    }
}

void CabinetSession::setHeartbeatPaused(bool paused)
{
    if (heartbeatPaused == paused)
        return;

    heartbeatPaused = paused;
    emit activity(paused ? tr("%1 已暂停心跳").arg(id) : tr("%1 已恢复心跳").arg(id));
    if (!paused)
        sendHeartbeat();
}

bool CabinetSession::publishLocker(int index)
{
    if (!registered || index < 0 || index >= lockers.size())
        return false;

    auto state = lockers.at(index).toObject();
    state.remove("size");
    return send(Type::State, state);
}

void CabinetSession::sendHeartbeat()
{
    if (registered && !heartbeatPaused)
        send(Type::Heartbeat, {{"uptime_ms", uptime.elapsed()}});
}

bool CabinetSession::send(Type type, const QJsonObject &payload)
{
    Error error;
    const Message envelope{type, id, sessionId, nextSequence, QDateTime::currentDateTimeUtc(),
                           std::nullopt, payload};
    const auto bytes = encode(envelope, error);
    if (bytes.isEmpty() || socket.write(bytes) != bytes.size()) {
        emit activity(tr("%1 发送失败：%2").arg(id, bytes.isEmpty() ? error.detail : socket.errorString()));
        socket.abort();
        scheduleRetry();
        return false;
    }

    emit activity(tr("%1 已发送 %2 #%3").arg(id, typeName(type)).arg(nextSequence));
    ++nextSequence;
    return true;
}

void CabinetSession::report(const QString &text)
{
    statusText = text;
    emit statusChanged();
    emit activity(QStringLiteral("%1 %2").arg(id, statusText));
}
