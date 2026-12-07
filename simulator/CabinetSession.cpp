#include "CabinetSession.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QJsonDocument>
#include <utility>

using namespace LockerProtocol;

namespace {
constexpr int SnapshotRetryMs = 5000;
}


CabinetSession::CabinetSession(QString id, QString name, QObject *parent)
    : QObject(parent), id(std::move(id)), name(std::move(name)), statusText(tr("已断开"))
{
    uptime.start();
    socket.setReadBufferSize(MaxFrameBytes + 2);
    retry.setSingleShot(true);
    retry.setTimerType(Qt::PreciseTimer);
    attemptTimeout.setSingleShot(true);
    heartbeat.setInterval(3000);
    delayedAck.setSingleShot(true);
    delayedAck.setTimerType(Qt::PreciseTimer);
    connect(&delayedAck, &QTimer::timeout, this, [this] {
        const auto payload = std::exchange(delayedPayload, {});
        const auto request = std::exchange(delayedRequest, {});
        if (canInject() && !request.isNull())
            send(Type::Ack, payload, request);
    });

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
    clearAckFaults();
    socket.abort();
    report(tr("已断开"));
}

void CabinetSession::beginConnection()
{
    if (!requested || socket.state() != QAbstractSocket::UnconnectedState)
        return;
    // 每次连接都启动新的会话并清空上一连接的半包和序号。
    decoder = FrameDecoder{};
    replies.clear();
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
    clearAckFaults();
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
    if (send(Type::Snapshot, snapshotPayload())) {
        sendHeartbeat();
        if (registered) {
            retrySeconds = 1;
            report(tr("已注册"));
            heartbeat.start();
        }
    }
}

void CabinetSession::setHeartbeatPaused(bool paused)
{
    if ((paused && !testMode) || heartbeatPaused == paused)
        return;

    heartbeatPaused = paused;
    emit activity(paused ? tr("%1 已暂停心跳").arg(id) : tr("%1 已恢复心跳").arg(id));
    if (!paused)
        sendHeartbeat();
}

bool CabinetSession::publishLocker(int index, bool duplicate)
{
    if (!registered || (duplicate && !canInject()) || index < 0 || index >= lockers.size())
        return false;

    auto state = lockers.at(index).toObject();
    state.remove("size");
    state.remove("active_purpose");
    return send(Type::State, state, {}, duplicate);
}

bool CabinetSession::canInject() const
{
    return testMode && registered && socket.peerAddress().isLoopback();
}

void CabinetSession::setTestMode(bool enabled)
{
    if (testMode == enabled)
        return;
    testMode = enabled;
    if (!enabled) {
        clearAckFaults();
        resetDoorTests();
        setHeartbeatPaused(false);
        if (registered && socket.peerAddress().isLoopback())
            send(Type::Snapshot, snapshotPayload());
    }
}

void CabinetSession::setAckFault(AckFault fault)
{
    if (canInject())
        ackFault = fault;
}

void CabinetSession::clearAckFaults()
{
    delayedAck.stop();
    delayedRequest = QUuid{};
    delayedPayload = {};
    ackFault = AckFault::None;
}

bool CabinetSession::sendMalformedTestFrame()
{
    if (!canInject())
        return false;
    const QByteArray invalid("{\n");
    if (socket.write(invalid) != invalid.size())
        return false;
    emit activity(tr("%1 已发送固定的错误 JSON 测试帧").arg(id));
    return true;
}

void CabinetSession::simulateDisconnect()
{
    if (!canInject())
        return;
    emit activity(tr("%1 已模拟连接中断，等待自动重连").arg(id));
    socket.abort();
    scheduleRetry();
}

void CabinetSession::publishHealthRecovery(int index)
{
    if (!canInject() || index < 0 || index >= lockers.size())
        return;
    const auto row = lockers.at(index).toObject();
    if (row.value("health").toString() != "NORMAL")
        return;
    send(Type::Event, {{"event_id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                       {"locker_id", row.value("locker_id")}, {"code", "door_fault_cleared"},
                       {"severity", "INFO"}, {"message", QStringLiteral("模拟格口健康状态恢复正常")}});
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

void CabinetSession::setLockers(const QJsonArray &value)
{
    lockers = value;
    for (int i = 0; i < lockers.size(); ++i)
        updateDoorTimer(i);
    for (auto it = doorTimers.cbegin(); it != doorTimers.cend(); ++it) {
        if (it.key() >= lockers.size())
            it.value()->stop();
    }
}

void CabinetSession::setShortDoorTimeout(bool enabled)
{
    doorTimeoutMs = enabled && testMode ? DoorTiming::TestAutoCloseMs : DoorTiming::AutoCloseMs;
}

void CabinetSession::setDoorJammed(int index, bool jammed)
{
    if ((jammed && !testMode) || index < 0 || index >= lockers.size())
        return;
    if (jammed)
        jammedDoors.insert(index);
    else
        jammedDoors.remove(index);
}

void CabinetSession::resetDoorTests()
{
    jammedDoors.clear();
    setShortDoorTimeout(false);
}

void CabinetSession::setExpiryWriter(std::function<bool(int, bool, QString &)> writer)
{
    writeExpiry = std::move(writer);
}

void CabinetSession::updateDoorTimer(int index)
{
    auto *clock = doorTimers.value(index);
    const auto row = lockers.at(index).toObject();
    if (row.value("door").toString() != "OPEN" || row.value("health").toString() != "NORMAL") {
        if (clock)
            clock->stop();
        return;
    }

    if (!clock) {
        clock = new QTimer(this);
        clock->setSingleShot(true);
        clock->setTimerType(Qt::PreciseTimer);
        connect(clock, &QTimer::timeout, this, [this, index] { expireDoor(index); });
        doorTimers.insert(index, clock);
    }
    if (!clock->isActive())
        clock->start(doorTimeoutMs);
}

void CabinetSession::expireDoor(int index)
{
    if (index < 0 || index >= lockers.size())
        return;

    auto row = lockers.at(index).toObject();
    if (row.value("door").toString() != "OPEN" || row.value("health").toString() != "NORMAL")
        return;
    const bool jammed = isDoorJammed(index);
    const auto lockerId = row.value("locker_id").toString();
    QString error;
    if (!writeExpiry || !writeExpiry(index, jammed, error)) {
        emit activity(tr("%1 自动关门未能保存：%2").arg(lockerId, error));
        if (writeExpiry)
            doorTimers.value(index)->start(SnapshotRetryMs);
        return;
    }

    if (jammed) {
        row.insert("health", QStringLiteral("FAULT"));
    } else {
        row.insert("door", QStringLiteral("CLOSED"));
        row.remove("active_purpose");
    }
    lockers.replace(index, row);
    emit lockerChanged(index);
    emit activity(jammed ? tr("%1 卡门，保持开启并标记故障").arg(lockerId)
                         : tr("%1 超时自动关闭").arg(lockerId));

    if (!publishLocker(index))
        return;
    const auto request = row.value("active_request_id");
    send(Type::Event, {{"event_id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                       {"locker_id", lockerId},
                       {"code", jammed ? "door_close_timeout" : "door_auto_closed"},
                       {"severity", jammed ? "WARN" : "INFO"},
                       {"message", jammed ? QStringLiteral("柜门自动关闭超时") : QStringLiteral("柜门已自动关闭")},
                       {"related_request_id", request.isUndefined() ? QJsonValue::Null : request}});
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
        if (action == "clear_locker") {
            QString error;
            const auto requestText = request.toString(QUuid::WithoutBraces);
            const auto closed = QStringLiteral("CLOSED");
            if (!writeDoor || !writeDoor(index, closed, requestText, action, error)) {
                emit activity(tr("%1 格口清空保存失败：%2").arg(lockerId, error));
                return QStringLiteral("SAVE_FAILED");
            }
            row.insert("door", closed);
            row.insert("occupancy", QStringLiteral("EMPTY"));
            row.insert("active_request_id", requestText);
            row.remove("active_purpose");
            lockers.replace(index, row);
            updateDoorTimer(index);
            emit lockerChanged(index);
            emit activity(tr("%1 已清空并关闭").arg(lockerId));
            return {};
        }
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
        updateDoorTimer(index);
        emit lockerChanged(index);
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
    const bool clear = action == "clear_locker";
    if (prior != replies.cend() && prior->commandHash == digest &&
        (!clear || prior->payload.value("ok").toBool())) {
        emit activity(tr("%1 重复请求，返回已保存的 ACK").arg(id));
        if (send(Type::Ack, prior->payload, request) && prior->payload.value("ok").toBool()) {
            if (action == "request_snapshot")
                send(Type::Snapshot, snapshotPayload(), request);
            if (clear) {
                for (int index = 0; index < lockers.size(); ++index) {
                    if (lockers.at(index).toObject().value("locker_id") == locker) {
                        publishLocker(index);
                        break;
                    }
                }
            }
        }
        return;
    }

    QString error;
    if (prior != replies.cend() && prior->commandHash != digest)
        error = QStringLiteral("REQUEST_CONFLICT");
    else if (replies.size() >= 1024 && !clear)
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
        if (!alreadyApplied)
            error = executeDoorCommand(payload, request);
        else if (!clear)
            error = QStringLiteral("REQUEST_CONFLICT");
    }

    const QJsonObject ack{{"action", action}, {"locker_id", locker.isUndefined() ? QJsonValue::Null : locker},
                          {"ok", error.isEmpty()}, {"error_code", error},
                          {"message", error.isEmpty() ? "accepted" : "rejected"}};
    if ((prior == replies.cend() && replies.size() < 1024) ||
        (clear && prior != replies.cend() && prior->commandHash == digest))
        replies.insert(request, {digest, ack});

    if (!sendCommandAck(action, ack, request) || !error.isEmpty())
        return;
    if (action == "request_snapshot") {
        send(Type::Snapshot, snapshotPayload(), request);
        return;
    }
    for (int index = 0; index < lockers.size(); ++index) {
        if (lockers.at(index).toObject().value("locker_id") == locker) {
            publishLocker(index);
            break;
        }
    }
}

bool CabinetSession::sendCommandAck(const QString &action, const QJsonObject &payload, const QUuid &request)
{
    const bool doorCommand = action == "open_door" || action == "close_door";
    if (!doorCommand || !canInject() || ackFault == AckFault::None ||
        (ackFault == AckFault::Delay && delayedAck.isActive()))
        return send(Type::Ack, payload, request);
    const auto fault = std::exchange(ackFault, AckFault::None);
    emit statusChanged();
    if (fault == AckFault::Drop) {
        emit activity(tr("%1 测试丢弃本次柜门命令的 ACK").arg(id));
    } else {
        delayedPayload = payload;
        delayedRequest = request;
        delayedAck.start(4000);
        emit activity(tr("%1 测试延迟本次柜门命令的 ACK 4 秒").arg(id));
    }
    return true;
}

bool CabinetSession::send(Type type, const QJsonObject &payload, std::optional<QUuid> request, bool duplicate)
{
    Error error;
    const Message envelope{type, id, sessionId, nextSequence, QDateTime::currentDateTimeUtc(),
                           request, payload};
    const auto bytes = encode(envelope, error);
    const auto outgoing = duplicate ? bytes + bytes : bytes;
    if (outgoing.isEmpty() || socket.write(outgoing) != outgoing.size()) {
        emit activity(tr("%1 发送失败：%2").arg(id, bytes.isEmpty() ? error.detail : socket.errorString()));
        socket.abort();
        scheduleRetry();
        return false;
    }

    emit activity(tr("%1 已发送 %2 #%3").arg(id, typeName(type)).arg(nextSequence));
    if (duplicate)
        emit activity(tr("%1 已重发相同序号 #%2 的测试帧").arg(id).arg(nextSequence));
    ++nextSequence;
    return true;
}

void CabinetSession::report(const QString &text)
{
    statusText = text;
    emit statusChanged();
    emit activity(QStringLiteral("%1 %2").arg(id, statusText));
}
