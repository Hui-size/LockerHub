#include "CabinetSession.h"

#include <QCryptographicHash>
#include <QJsonDocument>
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
    lastIncoming = 0;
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
        if (message.deviceId != id || message.sessionId != sessionId || message.sequence <= lastIncoming)
            continue;

        if (!registered && message.type == Type::RegisterAck && message.sequence == 1) {
            lastIncoming = message.sequence;
            handleRegistration(message);
        } else if (registered && message.type == Type::Command) {
            lastIncoming = message.sequence;
            handleCommand(message);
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
    if (send(Type::Snapshot, snapshotPayload())) {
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
    state.remove("active_purpose");
    return send(Type::State, state);
}

QJsonObject CabinetSession::snapshotPayload() const
{
    QJsonArray snapshot;
    for (const auto value : lockers) {
        auto row = value.toObject();
        row.remove("active_purpose");
        snapshot.append(row);
    }
    return {{"lockers", snapshot}};
}

void CabinetSession::sendHeartbeat()
{
    if (registered && !heartbeatPaused)
        send(Type::Heartbeat, {{"uptime_ms", uptime.elapsed()}});
}

void CabinetSession::setDoorWriter(std::function<bool(int, const QString &, const QString &, const QString &, QString &)> writer)
{
    writeDoor = std::move(writer);
}

QString CabinetSession::executeDoorCommand(const QJsonObject &payload, const QUuid &request)
{
    const auto action = payload.value("action").toString();
    const auto lockerId = payload.value("locker_id").toString();
    const auto params = payload.value("params").toObject();
    const auto expectedOpen = action == "close_door";
    const auto purpose = payload.value("purpose").toString();
    for (int index = 0; index < lockers.size(); ++index) {
        auto row = lockers.at(index).toObject();
        if (row.value("locker_id").toString() != lockerId)
            continue;
        if (row.value("health").toString() != "NORMAL")
            return QStringLiteral("FAULT");
        if (row.contains("active_purpose"))
            return QStringLiteral("BUSY");
        const auto occupancy = row.value("occupancy").toString();
        if (purpose == "maintenance" && !expectedOpen && occupancy != "EMPTY")
            return QStringLiteral("BUSY");
        if ((purpose == "deposit" && occupancy != "EMPTY") ||
            (purpose == "pickup" && occupancy != "OCCUPIED"))
            return QStringLiteral("INVALID_STATE");
        const auto prior = params.value("operation_request_id");
        if (expectedOpen && !prior.isUndefined() &&
            QUuid(prior.toString()) != QUuid(row.value("active_request_id").toString()))
            return QStringLiteral("REQUEST_CONFLICT");
        const auto door = row.value("door").toString();
        if (door != (expectedOpen ? "OPEN" : "CLOSED"))
            return QStringLiteral("INVALID_STATE");

        QString error;
        const auto target = expectedOpen ? QStringLiteral("CLOSED") : QStringLiteral("OPEN");
        const auto requestText = request.toString(QUuid::WithoutBraces);
        if (!writeDoor || !writeDoor(index, target, requestText, purpose, error)) {
            emit activity(tr("%1 柜门状态保存失败：%2").arg(id, error));
            return QStringLiteral("SAVE_FAILED");
        }

        row.insert("door", target);
        row.insert("active_request_id", requestText);
        if (purpose == "deposit" || purpose == "pickup")
            row.insert("active_purpose", purpose);
        else
            row.remove("active_purpose");
        lockers.replace(index, row);
        emit lockerChanged();
        return {};
    }
    return QStringLiteral("UNKNOWN_LOCKER");
}

void CabinetSession::handleCommand(const Message &message)
{
    if (!message.requestId)
        return;

    const auto request = *message.requestId;
    const auto &payload = message.payload;
    const auto action = payload.value("action").toString();
    const auto locker = payload.value("locker_id");
    const auto digest = QCryptographicHash::hash(QJsonDocument(payload).toJson(QJsonDocument::Compact),
                                                 QCryptographicHash::Sha256);
    const auto prior = replies.constFind(request);
    if (prior != replies.cend() && prior->commandHash == digest) {
        emit activity(tr("%1 重复请求，返回已保存的 ACK").arg(id));
        if (send(Type::Ack, prior->payload, request) && action == "request_snapshot" &&
            prior->payload.value("ok").toBool())
            send(Type::Snapshot, snapshotPayload());
        return;
    }

    QString error;
    if (prior != replies.cend())
        error = QStringLiteral("REQUEST_CONFLICT");
    else if (replies.size() >= 1024)
        error = QStringLiteral("BUSY");
    else if (payload.value("purpose").toString() != "maintenance" &&
             !((payload.value("purpose").toString() == "deposit" ||
                payload.value("purpose").toString() == "pickup") && action == "open_door"))
        error = QStringLiteral("INVALID_PURPOSE");
    else if (action != "request_snapshot") {
        // 快照中保留的最近一次请求编号在模拟器重启后仍能阻止同一请求再执行。
        bool alreadyApplied = false;
        for (const auto value : lockers) {
            if (QUuid(value.toObject().value("active_request_id").toString()) == request) {
                alreadyApplied = true;
                break;
            }
        }
        error = alreadyApplied ? QStringLiteral("REQUEST_CONFLICT") : executeDoorCommand(payload, request);
    }

    const QJsonObject ack{{"action", action}, {"locker_id", locker.isUndefined() ? QJsonValue::Null : locker},
                          {"ok", error.isEmpty()}, {"error_code", error},
                          {"message", error.isEmpty() ? "accepted" : "rejected"}};
    if (prior == replies.cend() && replies.size() < 1024)
        replies.insert(request, {digest, ack});

    if (!send(Type::Ack, ack, request) || !error.isEmpty())
        return;
    if (action == "request_snapshot") {
        send(Type::Snapshot, snapshotPayload());
        return;
    }
    for (int index = 0; index < lockers.size(); ++index) {
        if (lockers.at(index).toObject().value("locker_id") == locker) {
            publishLocker(index);
            break;
        }
    }
}

bool CabinetSession::send(Type type, const QJsonObject &payload, std::optional<QUuid> request)
{
    Error error;
    const Message envelope{type, id, sessionId, nextSequence, QDateTime::currentDateTimeUtc(),
                           request, payload};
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
