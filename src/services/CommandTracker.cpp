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
            finish(lockerId, OperationState::Uncertain, reason);
        }
    });
    timer.start();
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
                    && locker.state.door != target;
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
    const MaintenanceCommand command{uuidText(request), cabinetId, lockerId, uuidText(session), action};
    const auto now = QDateTime::currentDateTimeUtc();
    if (!repository->beginMaintenance(command, now, now.addMSecs(ackTimeoutMs))) {
        publish(lockerId, tr("无法创建维护操作：%1").arg(repository->errorText()));
        return false;
    }

    pending.insert(lockerId, {command, target, OperationState::Sent,
                             QDeadlineTimer(ackTimeoutMs, Qt::PreciseTimer), false, false, false});
    refreshHolds();
    const QJsonObject payload{{"action", action}, {"locker_id", lockerId}, {"purpose", "maintenance"},
                              {"params", QJsonObject{}}};
    if (!server->sendCommand(cabinetId, session, request, payload)) {
        finish(lockerId, OperationState::Uncertain, tr("命令发送异常，柜门结果待核对"));
        return false;
    }

    publish(lockerId, tr("命令已发送，等待 ACK"));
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
        finish(lockerId, OperationState::Uncertain, tr("ACK 超时，柜门结果待核对"));
        return;
    }

    if (!message.payload.value("ok").toBool()) {
        const auto code = message.payload.value("error_code").toString().left(80);
        finish(lockerId, it->doorConfirmed ? OperationState::Uncertain : OperationState::Failed,
               it->doorConfirmed ? tr("拒绝应答与设备状态矛盾，待核对") : tr("设备拒绝命令：%1").arg(code), true);
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    if (!repository->setMaintenancePhase(it->command, it->phase, OperationState::Acked, now,
                                         now.addMSecs(stateTimeoutMs), {}, true)) {
        finish(lockerId, OperationState::Uncertain, tr("ACK 写入失败，柜门结果待核对"), true);
        return;
    }
    it->phase = OperationState::Acked;
    it->deadline = QDeadlineTimer(stateTimeoutMs, Qt::PreciseTimer);
    if (it->doorConfirmed)
        finish(lockerId, OperationState::Succeeded, tr("柜门状态已确认"));
    else
        publish(lockerId, tr("设备已应答，等待柜门状态"));
}

void CommandTracker::observeDoor(const Message &message)
{
    const auto lockerId = message.payload.value("locker_id").toString();
    auto it = pending.find(lockerId);
    if (it == pending.end() || it->settling || it->deadline.hasExpired() ||
        it->command.cabinetId != message.deviceId || it->command.sessionId != uuidText(message.sessionId))
        return;

    const auto target = it->target == DoorState::Open ? QStringLiteral("OPEN") : QStringLiteral("CLOSED");
    it->doorConfirmed = QUuid(message.payload.value("active_request_id").toString()) == QUuid(it->command.id)
        && message.payload.value("door").toString() == target;
    // 先到的有效状态暂存，只有同一请求 ACK 匹配后才完成。
    if (it->doorConfirmed && it->phase == OperationState::Acked)
        finish(lockerId, OperationState::Succeeded, tr("柜门状态已确认"));
}

void CommandTracker::finish(const QString &lockerId, OperationState result,
                            const QString &text, bool receivedAck)
{
    auto it = pending.find(lockerId);
    if (it == pending.end())
        return;
    it->ackReceived = it->ackReceived || receivedAck;
    if (!repository->setMaintenancePhase(it->command, it->phase, result, QDateTime::currentDateTimeUtc(),
                                         {}, result == OperationState::Succeeded ? QString() : text,
                                         it->ackReceived)) {
        it->settling = true;
        it->deadline = QDeadlineTimer(1000, Qt::PreciseTimer);
        publish(lockerId, tr("维护结果写入失败，格口继续保留"));
        return;
    }

    pending.erase(it);
    refreshHolds();
    publish(lockerId, text);
}

void CommandTracker::refreshHolds()
{
    QSet<QString> held;
    if (repository->readAllocationHolds(held))
        service->setAllocationHolds(held);
    else
        service->setAllocationHolds(std::nullopt);
}

void CommandTracker::publish(const QString &lockerId, const QString &text)
{
    statuses.insert(lockerId, text);
    emit changed();
}

QString CommandTracker::status(const QString &lockerId) const
{
    if (statuses.contains(lockerId))
        return statuses.value(lockerId);
    return service->isAllocationHeld(lockerId) ? tr("格口暂不可维护") : QString{};
}

int CommandTracker::awaitingAck() const
{
    return static_cast<int>(std::count_if(pending.cbegin(), pending.cend(), [](const Pending &entry) {
        return !entry.settling && entry.phase == OperationState::Sent;
    }));
}
