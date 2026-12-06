#include "DeviceSync.h"

#include "LockerService.h"
#include "../network/TcpServer.h"

#include <QDebug>
#include <QJsonArray>
#include <algorithm>
#include <utility>

using namespace LockerProtocol;

namespace {
constexpr qint64 HeartbeatTimeoutMs = 10000;

std::optional<LockerUpdate> readUpdate(const QJsonObject &payload)
{
    static const QStringList doors{"UNKNOWN", "CLOSED", "OPEN"};
    static const QStringList occupancy{"UNKNOWN", "EMPTY", "OCCUPIED"};
    static const QStringList health{"UNKNOWN", "NORMAL", "FAULT"};
    const auto id = payload.value("locker_id").toString();
    const auto door = doors.indexOf(payload.value("door").toString());
    const auto occupied = occupancy.indexOf(payload.value("occupancy").toString());
    const auto condition = health.indexOf(payload.value("health").toString());
    if (id.isEmpty() || door < 0 || occupied < 0 || condition < 0)
        return std::nullopt;
    return LockerUpdate{id, {static_cast<DoorState>(door), static_cast<OccupancyState>(occupied),
                             static_cast<LockerHealth>(condition)}};
}

std::optional<QList<LockerUpdate>> readSnapshot(const Cabinet &cabinet, const QJsonArray &lockers)
{
    static const QStringList sizes{"S", "M", "L"};
    if (lockers.size() != cabinet.lockers.size())
        return std::nullopt;

    QList<LockerUpdate> updates;
    for (const auto row : lockers) {
        const auto object = row.toObject();
        const auto update = readUpdate(object);
        if (!update)
            return std::nullopt;
        const auto found = std::find_if(cabinet.lockers.cbegin(), cabinet.lockers.cend(),
            [&update](const Locker &locker) { return locker.id == update->lockerId; });
        if (found == cabinet.lockers.cend() ||
            sizes.at(static_cast<int>(found->size)) != object.value("size").toString())
            return std::nullopt;
        updates.append(*update);
    }
    return updates;
}
} // namespace

DeviceSync::DeviceSync(TcpServer *server, LockerService *service, QObject *parent)
    : QObject(parent), server(server), service(service)
{
    connect(server, &TcpServer::deviceRegistered, this, [this](const QString &id, const QUuid &session) {
        watches.insert(id, {session, QDeadlineTimer(HeartbeatTimeoutMs, Qt::PreciseTimer), false, false, std::nullopt});
    });
    connect(server, &TcpServer::deviceDisconnected, this, [this](const QString &id, const QUuid &session) {
        const auto it = watches.find(id);
        if (it != watches.end() && it->session == session) {
            watches.erase(it);
            this->service->markOffline(id);
        }
    });
    connect(server, &TcpServer::messageReceived, this, &DeviceSync::receive);
    watchdog.setInterval(200);
    watchdog.setTimerType(Qt::PreciseTimer);
    connect(&watchdog, &QTimer::timeout, this, [this] {
        const auto ids = watches.keys();
        for (const auto &id : ids) {
            const auto it = watches.constFind(id);
            if (it != watches.cend() && it->deadline.hasExpired())
                expire(id);
        }
    });
    watchdog.start();
}

int DeviceSync::cabinetIndex(const QString &id) const
{
    const auto &cabinets = service->cabinets();
    for (int index = 0; index < cabinets.size(); ++index) {
        if (cabinets.at(index).id == id)
            return index;
    }
    return -1;
}

void DeviceSync::receive(const Message &message)
{
    auto it = watches.find(message.deviceId);
    if (it == watches.end() || it->session != message.sessionId)
        return;
    if (it->deadline.hasExpired()) {
        expire(message.deviceId);
        return;
    }

    const int index = cabinetIndex(message.deviceId);
    if (index < 0)
        return;
    if (message.type == Type::Heartbeat) {
        if (it->synchronized)
            it->deadline.setRemainingTime(HeartbeatTimeoutMs, Qt::PreciseTimer);
        it->heartbeatSeen = true;
        const auto pending = std::exchange(it->pending, std::nullopt);
        if (pending)
            applySnapshot(index, it->session, *pending);
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    const auto *cabinet = service->cabinetAt(index);
    if (message.type == Type::Snapshot) {
        const auto updates = readSnapshot(*cabinet, message.payload.value("lockers").toArray());
        if (!updates) {
            it->pending.reset();
            qWarning() << "Snapshot conflicts with cabinet inventory" << message.deviceId;
            emit snapshotRejected(message.deviceId);
            return;
        }

        const Snapshot snapshot{*updates, now};
        // 收齐快照及首条心跳以后，才发布在线数据。
        if (it->heartbeatSeen) {
            if (applySnapshot(index, it->session, snapshot))
                emit snapshotReportApplied(message);
        } else {
            it->pending = snapshot;
        }
    } else if (message.type == Type::State) {
        const auto update = readUpdate(message.payload);
        if (!it->synchronized) {
            if (update && it->pending) {
                for (auto &entry : it->pending->updates) {
                    if (entry.lockerId == update->lockerId) {
                        entry = *update;
                        it->pending->receivedAt = now;
                        break;
                    }
                }
            }
            return;
        }
        if (update && service->applyState(message.deviceId, *update, now)) {
            const QStringList empty = update->state.occupancy == OccupancyState::Empty
                ? QStringList{update->lockerId} : QStringList{};
            emit reportApplied(index, empty);
            emit lockerReportApplied(message);
        }
    }
}

bool DeviceSync::applySnapshot(int index, QUuid session, const Snapshot &snapshot)
{
    const auto id = service->cabinetAt(index)->id;
    if (!service->applySnapshot(id, snapshot.updates, snapshot.receivedAt))
        return false;
    auto watch = watches.find(id);
    if (watch == watches.end() || watch->session != session)
        return false;
    if (!watch->synchronized) {
        watch->synchronized = true;
        watch->deadline.setRemainingTime(HeartbeatTimeoutMs, Qt::PreciseTimer);
        server->enableControl(id, session);
    }
    emit snapshotApplied(id);

    QStringList empty;
    for (const auto &update : snapshot.updates) {
        if (update.state.occupancy == OccupancyState::Empty)
            empty.append(update.lockerId);
    }
    emit reportApplied(index, empty);
    return true;
}

void DeviceSync::expire(const QString &deviceId)
{
    const auto session = watches.take(deviceId).session;
    service->markOffline(deviceId);
    // 过期会话无法恢复数据，设备须重新注册并重新上报完整快照。
    server->disconnectDevice(deviceId, session);
}
