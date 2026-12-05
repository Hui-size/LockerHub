#include "DoorMonitor.h"

#include "../network/TcpServer.h"
#include "AlarmService.h"
#include "LockerService.h"

namespace {
const auto AlarmCode = QStringLiteral("door_close_timeout");
}

DoorMonitor::DoorMonitor(TcpServer *server, LockerService *service, AlarmService *alarms,
                         QObject *parent, int monitorMs)
    : QObject(parent), service(service), alarms(alarms), monitorMs(qMax(1, monitorMs))
{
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
                    auto watch = watches.find(lockerId);
                    if (watch != watches.end())
                        watch->reported = true;
                    this->alarms->raise(cabinet.id, lockerId, AlarmCode, tr("模拟器报告柜门自动关闭超时"));
                    return;
                }
            }
        }
    });

    timer.setInterval(200);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] {
        for (auto watch = watches.begin(); watch != watches.end(); ++watch) {
            if (!watch->reported && watch->deadline.hasExpired()) {
                watch->reported = true;
                this->alarms->raise(watch->cabinetId, watch.key(), AlarmCode, tr("主端计时到期，未收到柜门关闭状态"));
            }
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
            auto &watch = watches[locker.id];
            if (locker.state.health == LockerHealth::Fault && !watch.reported) {
                watch.reported = true;
                alarms->raise(cabinet->id, locker.id, AlarmCode, tr("格口上报柜门开启且故障"));
            }
        } else {
            watches.remove(locker.id);
            if (live && locker.state.door == DoorState::Closed && locker.state.health == LockerHealth::Normal)
                alarms->resolve(cabinet->id, locker.id, AlarmCode);
        }
    }
}
