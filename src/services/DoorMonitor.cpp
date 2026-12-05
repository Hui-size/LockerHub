#include "DoorMonitor.h"

#include "../network/TcpServer.h"
#include "LockerService.h"

namespace {
const auto AlarmCode = QStringLiteral("door_close_timeout");
}

DoorMonitor::DoorMonitor(TcpServer *server, LockerService *service, LockerRepository *repository,
                         QObject *parent, int monitorMs)
    : QObject(parent), service(service), repository(repository), monitorMs(qMax(1, monitorMs))
{
    if (repository) {
        QList<AlarmRecord> saved;
        if (!repository->readAlarms(saved)) {
            storageError = tr("未能读取柜门告警");
        } else {
            for (const auto &alarm : saved) {
                if (alarm.code == AlarmCode && (alarm.status == "ACTIVE" || alarm.status == "CONFIRMED"))
                    alarms.insert(alarm.lockerId, alarm);
            }
        }
    }

    connect(service, &LockerService::cabinetChanged, this, &DoorMonitor::updateCabinet);
    connect(server, &TcpServer::messageReceived, this, [this](const LockerProtocol::Message &message) {
        if (message.type != LockerProtocol::Type::Event || message.payload.value("code").toString() != AlarmCode)
            return;
        const auto lockerId = message.payload.value("locker_id").toString();
        for (const auto &cabinet : this->service->cabinets()) {
            if (cabinet.id != message.deviceId || cabinet.connection != ConnectionState::Online ||
                !cabinet.snapshotSynchronized)
                continue;
            for (const auto &locker : cabinet.lockers) {
                if (locker.id == lockerId && locker.state.door == DoorState::Open) {
                    raise(cabinet.id, lockerId, tr("模拟器报告柜门自动关闭超时"));
                    return;
                }
            }
        }
    });

    timer.setInterval(200);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] {
        const auto keys = watches.keys();
        for (const auto &lockerId : keys) {
            const auto watch = watches.value(lockerId);
            if (watch.deadline.hasExpired())
                raise(watch.cabinetId, lockerId, tr("主端计时到期，未收到柜门关闭状态"));
        }
    });
    timer.start();
}

void DoorMonitor::updateCabinet(int index)
{
    const auto *cabinet = service->cabinetAt(index);
    if (!cabinet)
        return;

    const bool live = cabinet->connection == ConnectionState::Online && cabinet->snapshotSynchronized;
    for (const auto &locker : cabinet->lockers) {
        if (live && locker.state.door == DoorState::Open) {
            if (!watches.contains(locker.id))
                watches.insert(locker.id, {cabinet->id, QDeadlineTimer(monitorMs, Qt::PreciseTimer)});
        } else {
            watches.remove(locker.id);
            if (live && locker.state.door == DoorState::Closed && locker.state.health == LockerHealth::Normal)
                resolve(locker.id);
        }
    }
}

void DoorMonitor::raise(const QString &cabinetId, const QString &lockerId, const QString &reason)
{
    if (alarms.contains(lockerId))
        return;

    const auto now = QDateTime::currentDateTimeUtc();
    AlarmRecord alarm{QUuid::createUuid().toString(QUuid::WithoutBraces), cabinetId, lockerId,
                      AlarmCode, QStringLiteral("WARN"), QStringLiteral("ACTIVE"), now, now, {}, {}, reason};
    if (repository && !repository->saveAlarm(alarm))
        storageError = tr("柜门告警写入失败");
    alarms.insert(lockerId, alarm);
    emit changed();
}

void DoorMonitor::resolve(const QString &lockerId)
{
    const auto it = alarms.constFind(lockerId);
    if (it == alarms.cend())
        return;

    auto alarm = *it;
    const auto now = QDateTime::currentDateTimeUtc();
    alarm.lastAt = qMax(now, alarm.lastAt);
    alarm.resolvedAt = alarm.lastAt;
    alarm.status = QStringLiteral("RESOLVED");
    if (repository && !repository->saveAlarm(alarm)) {
        storageError = tr("柜门告警恢复记录写入失败");
        emit changed();
        return;
    }

    alarms.remove(lockerId);
    if (alarms.isEmpty())
        storageError.clear();
    emit changed();
}

QString DoorMonitor::notice() const
{
    QStringList ids = alarms.keys();
    ids.sort();
    QStringList lines;
    if (!ids.isEmpty())
        lines.append(tr("柜门关闭超时：%1").arg(ids.join(QStringLiteral("、"))));
    if (!storageError.isEmpty())
        lines.append(storageError);
    return lines.join(' ');
}
