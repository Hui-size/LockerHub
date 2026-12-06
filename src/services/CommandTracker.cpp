#include "CommandTracker.h"

#include "DeviceSync.h"
#include "LockerService.h"
#include "../network/TcpServer.h"

#include <QDebug>
#include <algorithm>

using namespace LockerProtocol;

namespace {
QString uuidText(const QUuid &value)
{
    return value.toString(QUuid::WithoutBraces);
}
}

CommandTracker::CommandTracker(TcpServer *server, DeviceSync *sync, LockerService *service,
                               LockerRepository *repository, QObject *parent, int ackMs, int stateMs)
    : QObject(parent), server(server), service(service), repository(repository),
      ackTimeoutMs(qMax(1, ackMs)), stateTimeoutMs(qMax(1, stateMs))
{
    connect(server, &TcpServer::messageReceived, this, &CommandTracker::receiveAck);
    connect(sync, &DeviceSync::lockerReportApplied, this, &CommandTracker::observeDoor);
    connect(server, &TcpServer::deviceDisconnected, this, [this](const QString &cabinet, const QUuid &session) {
        for (const auto &lockerId : pending.keys()) {
            const auto &entry = pending[lockerId];
            if (entry.command.cabinetId == cabinet && entry.command.sessionId == uuidText(session))
                finish(lockerId, OperationState::Uncertain, tr("连接中断，柜门结果待核对"));
        }
    });
    timer.setInterval(100);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] {
        for (const auto &lockerId : pending.keys()) {
            const auto it = pending.constFind(lockerId);
            if (it == pending.cend() || !it->deadline.hasExpired())
                continue;
            const auto reason = it->settling ? tr("写入失败，柜门结果待核对")
                : it->phase == OperationState::Sent ? tr("ACK 超时，柜门结果待核对")
                                                  : tr("状态确认超时，柜门结果待核对");
            finish(lockerId, OperationState::Uncertain, reason, false,
                   it->settling ? QString{} : QStringLiteral("command_timeout"));
        }
    });
    timer.start();
    reviewRetry.setInterval(2000);
    connect(&reviewRetry, &QTimer::timeout, this, &CommandTracker::sendPendingReviewClears);
    reviewRetry.start();
}

bool CommandTracker::canSend(const QString &cabinetId, const QString &lockerId, DoorState target) const
{
    if (pending.contains(lockerId) || service->isAllocationHeld(lockerId) ||
        server->deviceSession(cabinetId).isNull() || (target != DoorState::Open && target != DoorState::Closed))
        return false;
    for (const auto &cabinet : service->cabinets()) {
        if (cabinet.id != cabinetId || cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized)
            continue;

        for (const auto &locker : cabinet.lockers) {
            if (locker.id == lockerId)
                return locker.state.health == LockerHealth::Normal && locker.state.door != DoorState::Unknown
                    && locker.state.door != target
                    && (target != DoorState::Open || locker.state.occupancy == OccupancyState::Empty);
        }
    }
    return false;
}

bool CommandTracker::requestDoor(const QString &cabinetId, const QString &lockerId, DoorState target)
{
    if (!canSend(cabinetId, lockerId, target))
        return false;

    const auto request = QUuid::createUuid();
    const auto session = server->deviceSession(cabinetId);
    const auto action = target == DoorState::Open ? QStringLiteral("open_door") : QStringLiteral("close_door");
    const LockerCommand command{uuidText(request), cabinetId, lockerId, uuidText(session), action};
    const auto now = QDateTime::currentDateTimeUtc();
    if (!repository->beginMaintenance(command, now, now.addMSecs(ackTimeoutMs))) {
        publish(command, tr("无法创建维护操作：%1").arg(repository->errorText()));
        return false;
    }

    return queueDoor(command, target);
}

bool CommandTracker::requestParcelDoor(const QString &cabinetId, const QString &lockerId, const QUuid &request,
                                       CommandPurpose purpose)
{
    const auto session = server->deviceSession(cabinetId);
    const LockerCommand command{uuidText(request), cabinetId, lockerId, uuidText(session),
                                QStringLiteral("open_door"), purpose};
    const auto now = QDateTime::currentDateTimeUtc();
    if (session.isNull() || pending.contains(lockerId) ||
        !repository->beginParcelCommand(command, now, now.addMSecs(ackTimeoutMs))) {
        const auto reason = session.isNull() ? tr("柜机连接已断开")
            : pending.contains(lockerId) ? tr("格口已有命令等待处理")
                                       : tr("无法登记业务开门命令：%1").arg(repository->errorText());
        const bool released = repository->releaseUnsentReservation(command.id, reason, now);
        refreshHolds();
        publish(command, released ? tr("%1，已撤销预留").arg(reason)
                                  : tr("%1，格口预留待核对").arg(reason));
        return false;
    }
    return queueDoor(command, DoorState::Open);
}

bool CommandTracker::queueDoor(const LockerCommand &command, DoorState target)
{
    pending.insert(command.lockerId, {command, target, OperationState::Sent,
                                     QDeadlineTimer(ackTimeoutMs, Qt::PreciseTimer), false, false, false});
    refreshHolds();
    const auto purpose = command.purpose == CommandPurpose::Deposit ? "deposit"
        : command.purpose == CommandPurpose::Pickup ? "pickup" : "maintenance";
    const QJsonObject payload{{"action", command.action}, {"locker_id", command.lockerId},
                              {"purpose", purpose}, {"params", QJsonObject{}}};
    if (!server->sendCommand(command.cabinetId, QUuid(command.sessionId), QUuid(command.id), payload)) {
        finish(command.lockerId, OperationState::Uncertain, tr("命令发送异常，柜门结果待核对"));
        return false;
    }

    publish(command, tr("开关门命令已发送，等待 ACK"));
    return true;
}

void CommandTracker::receiveAck(const Message &message)
{
    if (message.type != Type::Ack || !message.requestId)
        return;

    const auto lockerId = message.payload.value("locker_id").toString();
    auto it = pending.find(lockerId);
    if (it == pending.end() || it->settling || it->phase != OperationState::Sent ||
        it->command.id != uuidText(*message.requestId) || it->command.cabinetId != message.deviceId ||
        it->command.sessionId != uuidText(message.sessionId) ||
        it->command.action != message.payload.value("action").toString())
        return;
    if (it->deadline.hasExpired()) {
        finish(lockerId, OperationState::Uncertain, tr("ACK 超时，柜门结果待核对"), false,
               QStringLiteral("command_timeout"));
        return;
    }

    if (!message.payload.value("ok").toBool()) {
        const auto code = message.payload.value("error_code").toString().left(80);
        finish(lockerId, it->doorConfirmed ? OperationState::Uncertain : OperationState::Failed,
               it->doorConfirmed ? tr("拒绝应答与设备状态矛盾，待核对") : tr("设备拒绝命令：%1").arg(code), true,
               it->doorConfirmed ? QStringLiteral("state_conflict") : QString{});
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    if (!repository->setCommandPhase(it->command, it->phase, OperationState::Acked, now,
                                         now.addMSecs(stateTimeoutMs), {}, true)) {
        finish(lockerId, OperationState::Uncertain, tr("ACK 写入失败，柜门结果待核对"), true);
        return;
    }
    it->phase = OperationState::Acked;
    it->deadline = QDeadlineTimer(stateTimeoutMs, Qt::PreciseTimer);
    if (it->doorConfirmed)
        confirmDoor(lockerId, it->command.purpose);
    else
        publish(it->command, tr("设备已应答，等待柜门状态"));
}

void CommandTracker::observeDoor(const Message &message)
{
    const auto lockerId = message.payload.value("locker_id").toString();
    const auto request = QUuid(message.payload.value("active_request_id").toString());
    if (!request.isNull() && message.payload.value("door").toString() == "CLOSED" &&
        message.payload.value("occupancy").toString() == "EMPTY") {
        bool confirmed = false;
        if (repository->confirmReviewClear({uuidText(request), message.deviceId, lockerId,
                                           uuidText(message.sessionId), QStringLiteral("clear_locker")}, confirmed)
            && confirmed) {
            refreshHolds();
            emit reviewSynchronized(message.deviceId, lockerId);
            emit changed();
        }
    }
    auto it = pending.find(lockerId);
    if (it == pending.end() || it->settling || it->deadline.hasExpired() ||
        it->command.cabinetId != message.deviceId || it->command.sessionId != uuidText(message.sessionId))
        return;
    if (it->command.purpose != CommandPurpose::Maintenance && message.payload.value("health").toString() == "FAULT") {
        finish(lockerId, OperationState::Uncertain, tr("格口上报故障，业务结果待核对"));
        return;
    }
    if (it->phase == OperationState::WaitClose) {
        observeParcelClose(it->command, message.payload);
        return;
    }

    const auto target = it->target == DoorState::Open ? QStringLiteral("OPEN") : QStringLiteral("CLOSED");
    it->doorConfirmed = QUuid(message.payload.value("active_request_id").toString()) == QUuid(it->command.id)
        && message.payload.value("door").toString() == target;
    // 先到的有效状态暂存，只有同一请求 ACK 匹配后才完成。
    if (it->doorConfirmed && it->phase == OperationState::Acked)
        confirmDoor(lockerId, it->command.purpose);
}

void CommandTracker::observeParcelClose(const LockerCommand &pendingCommand, const QJsonObject &state)
{
    const LockerCommand command = pendingCommand;
    const bool related = QUuid(state.value("active_request_id").toString()) == QUuid(command.id);
    const bool pickup = command.purpose == CommandPurpose::Pickup;
    const auto occupancy = state.value("occupancy").toString();
    const bool expected = occupancy == (pickup ? "EMPTY" : "OCCUPIED");
    const bool healthy = state.value("health").toString() == "NORMAL";
    if (state.value("door").toString() != "CLOSED") {
        if (related && expected && healthy)
            publish(command, pickup ? tr("已模拟取出，等待关闭柜门") : tr("已模拟放入，等待关闭柜门"));
        return;
    }

    if (!related || !expected || !healthy) {
        QString reason = tr("关门状态与业务操作不一致，待核对");
        if (related && healthy && pickup && occupancy == "OCCUPIED")
            reason = tr("关门时包裹仍在，取件待核对");
        if (related && healthy && !pickup && occupancy == "EMPTY")
            reason = tr("空门已关闭，存件待核对");
        finish(command.lockerId, OperationState::Uncertain, reason, false, QStringLiteral("state_conflict"));
        return;
    }

    DepositReceipt receipt;
    const auto now = QDateTime::currentDateTimeUtc();
    const bool saved = pickup ? repository->completePickup(command, now)
                              : repository->completeDeposit(command, now, receipt);
    if (!saved) {
        finish(command.lockerId, OperationState::Uncertain,
               pickup ? tr("取件写入失败，等待核对") : tr("存件写入失败，等待核对"));
        return;
    }

    pending.remove(command.lockerId);
    refreshHolds();
    publish(command, pickup ? tr("取件成功") : tr("存件成功"));
    if (!pickup)
        emit depositCompleted(receipt.parcelId, command.lockerId, receipt.code);
}

void CommandTracker::confirmDoor(const QString &lockerId, CommandPurpose purpose)
{
    if (purpose == CommandPurpose::Maintenance)
        finish(lockerId, OperationState::Succeeded, tr("柜门状态已确认"));
    else
        finish(lockerId, OperationState::WaitClose, purpose == CommandPurpose::Pickup
            ? tr("柜门已开启，取件待处理") : tr("柜门已开启，存件待处理"));
}

void CommandTracker::finish(const QString &lockerId, OperationState result,
                            const QString &text, bool receivedAck, const QString &alarmCode)
{
    auto it = pending.find(lockerId);
    if (it == pending.end())
        return;
    const auto command = it->command;
    if (!alarmCode.isEmpty())
        emit anomalyRaised(command.cabinetId, lockerId, alarmCode, text);
    it->ackReceived = it->ackReceived || receivedAck;
    if (!repository->setCommandPhase(it->command, it->phase, result, QDateTime::currentDateTimeUtc(),
                                         {}, result == OperationState::Succeeded || result == OperationState::WaitClose
                                             ? QString() : text,
                                         it->ackReceived)) {
        it->settling = true;
        it->deadline = QDeadlineTimer(1000, Qt::PreciseTimer);
        publish(command, tr("操作结果写入失败，格口继续保留"));
        return;
    }

    if (result == OperationState::WaitClose) {
        // 开门只结束本次命令的确认阶段，继续保留存件操作并监控会话。
        it->phase = OperationState::WaitClose;
        it->deadline = QDeadlineTimer(QDeadlineTimer::Forever);
    } else {
        pending.erase(it);
    }
    refreshHolds();
    publish(command, text);
}

void CommandTracker::refreshHolds()
{
    QSet<QString> held;
    if (repository->readAllocationHolds(held))
        service->setAllocationHolds(held);
    else
        service->setAllocationHolds(std::nullopt);
}

void CommandTracker::reviewCleared(const QString &lockerId, const QString &operationId)
{
    const auto previous = statuses.constFind(lockerId);
    if (!operationId.isEmpty() && previous != statuses.cend() && previous->first == operationId)
        statuses.remove(lockerId);
    refreshHolds();
    emit changed();
    sendPendingReviewClears();
}

void CommandTracker::sendPendingReviewClears()
{
    if (!server->isListening())
        return;
    QList<LockerCommand> commands;
    if (!repository->readPendingReviewClears(commands))
        return;
    for (const auto &command : commands) {
        const QUuid session = server->deviceSession(command.cabinetId);
        if (!server->canControl(command.cabinetId, session))
            continue;
        server->sendCommand(command.cabinetId, session, QUuid(command.id),
            {{"action", command.action}, {"purpose", "maintenance"},
             {"locker_id", command.lockerId}, {"params", QJsonObject{}}});
    }
}

void CommandTracker::publish(const LockerCommand &command, const QString &text)
{
    statuses.insert(command.lockerId, {command.id, text});
    emit changed();
}

QString CommandTracker::status(const QString &lockerId, const QString &operationId) const
{
    const auto status = statuses.constFind(lockerId);
    if (status != statuses.cend() && (operationId.isEmpty() || status->first == operationId))
        return status->second;
    return operationId.isEmpty() && service->isAllocationHeld(lockerId) ? tr("格口暂不可维护") : QString{};
}

int CommandTracker::awaitingAck() const
{
    return static_cast<int>(std::count_if(pending.cbegin(), pending.cend(), [](const Pending &entry) {
        return !entry.settling && entry.phase == OperationState::Sent;
    }));
}
