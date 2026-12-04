#include "LockerService.h"

#include <QDebug>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRectF>
#include <QSet>
#include <algorithm>

namespace {

QList<Cabinet> loadInventory()
{
    QFile source(QStringLiteral(":/lockerhub/campus.json"));
    if (!source.open(QIODevice::ReadOnly)) {
        return {};
    }

    const auto root = QJsonDocument::fromJson(source.readAll()).object();
    const auto sizes = root.value(QStringLiteral("lockerSizes")).toArray();
    const auto entries = root.value(QStringLiteral("cabinets")).toArray();
    if (entries.size() != 3 || sizes.size() != 12) {
        return {};
    }

    const QHash<QString, LockerSize> sizeByCode{
        {QStringLiteral("S"), LockerSize::Small},
        {QStringLiteral("M"), LockerSize::Medium},
        {QStringLiteral("L"), LockerSize::Large}
    };
    QSet<QString> ids;
    QList<Cabinet> inventory;
    for (const auto &entry : entries) {
        const auto item = entry.toObject();
        Cabinet cabinet{
            item.value(QStringLiteral("id")).toString(),
            item.value(QStringLiteral("location")).toString(),
            QPointF(item.value(QStringLiteral("x")).toDouble(-1),
                    item.value(QStringLiteral("y")).toDouble(-1)),
            {}, ConnectionState::Unknown, false, {}
        };
        if (!isCabinetId(cabinet.id) || ids.contains(cabinet.id) || cabinet.location.isEmpty() ||
            !QRectF(0, 0, 800, 480).contains(cabinet.mapPosition) ||
            item.value(QStringLiteral("lockerCount")).toInt() != sizes.size()) {
            return {};
        }

        ids.insert(cabinet.id);
        for (int index = 0; index < sizes.size(); ++index) {
            const auto code = sizeByCode.constFind(sizes.at(index).toString());
            if (code == sizeByCode.cend()) {
                return {};
            }
            const int number = index + 1;
            cabinet.lockers.append({makeLockerId(cabinet.id, number), number, code.value(), {}, {}});
        }
        inventory.append(cabinet);
    }
    return inventory;
}

bool updateLocker(Locker &locker, const LockerState &state, const QDateTime &receivedAt)
{
    if (locker.state == state && locker.receivedAt == receivedAt) {
        return false;
    }
    locker.state = state;
    locker.receivedAt = receivedAt;
    return true;
}

} // namespace

LockerService::LockerService(QObject *parent)
    : QObject(parent), inventory(loadInventory())
{
    if (inventory.isEmpty()) {
        qWarning() << "Missing or invalid campus locker inventory";
    }
}

const Cabinet *LockerService::cabinetAt(int index) const
{
    return index >= 0 && index < inventory.size() ? &inventory.at(index) : nullptr;
}

int LockerService::findCabinet(const QString &id) const
{
    for (int index = 0; index < inventory.size(); ++index) {
        if (inventory.at(index).id == id) {
            return index;
        }
    }
    return -1;
}

int LockerService::findLocker(const Cabinet &cabinet, const QString &id)
{
    for (int index = 0; index < cabinet.lockers.size(); ++index) {
        if (cabinet.lockers.at(index).id == id) {
            return index;
        }
    }
    return -1;
}

std::optional<int> LockerService::availableCount(const Cabinet &cabinet) const
{
    if (cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized || !allocationHolds)
        return std::nullopt;

    return static_cast<int>(std::count_if(cabinet.lockers.cbegin(), cabinet.lockers.cend(),
        [this, &cabinet](const Locker &locker) {
            return !allocationHolds->contains(locker.id) && canAllocate(cabinet, locker, {}, {});
        }));
}

bool LockerService::isAllocationHeld(const QString &lockerId) const
{
    return !allocationHolds || allocationHolds->contains(lockerId);
}

void LockerService::setAllocationHolds(const std::optional<QSet<QString>> &held)
{
    if (held == allocationHolds)
        return;

    QList<std::optional<int>> previousCounts;
    for (const auto &cabinet : inventory)
        previousCounts.append(availableCount(cabinet));
    allocationHolds = held;
    for (int index = 0; index < inventory.size(); ++index) {
        if (previousCounts.at(index) != availableCount(inventory.at(index)))
            emit cabinetChanged(index);
    }
}
bool LockerService::applySnapshot(const QString &cabinetId, const QList<LockerUpdate> &updates,
                                  const QDateTime &receivedAt)
{
    const int cabinetIndex = findCabinet(cabinetId);
    const auto *current = cabinetAt(cabinetIndex);
    if (!current || !receivedAt.isValid() || updates.size() != current->lockers.size()) {
        return false;
    }

    QSet<int> visited;
    QList<int> positions;
    for (const auto &update : updates) {
        const int position = findLocker(*current, update.lockerId);
        if (position < 0 || visited.contains(position) || !update.state.isValid()) {
            return false;
        }
        positions.append(position);
        visited.insert(position);
    }

    // 校验完整快照后才更新库存。通知发出时，订阅者读取到的始终是完整状态。
    auto &cabinet = inventory[cabinetIndex];
    QList<int> changedRows;
    for (int index = 0; index < updates.size(); ++index) {
        const int position = positions.at(index);
        if (updateLocker(cabinet.lockers[position], updates.at(index).state, receivedAt)) {
            changedRows.append(position);
        }
    }
    const bool cabinetChangedState = cabinet.connection != ConnectionState::Online
        || !cabinet.snapshotSynchronized || cabinet.receivedAt != receivedAt;
    cabinet.connection = ConnectionState::Online;
    cabinet.snapshotSynchronized = true;
    cabinet.receivedAt = receivedAt;
    for (int row : changedRows) {
        emit lockerChanged(cabinetIndex, row);
    }
    if (cabinetChangedState || !changedRows.isEmpty()) {
        emit cabinetChanged(cabinetIndex);
    }
    return true;
}

bool LockerService::applyState(const QString &cabinetId, const LockerUpdate &update,
                               const QDateTime &receivedAt)
{
    const int cabinetIndex = findCabinet(cabinetId);
    const auto *current = cabinetAt(cabinetIndex);
    if (!current || !receivedAt.isValid() || current->connection != ConnectionState::Online
        || !current->snapshotSynchronized || !update.state.isValid()) {
        return false;
    }
    const int row = findLocker(*current, update.lockerId);
    if (row < 0) {
        return false;
    }

    auto &cabinet = inventory[cabinetIndex];
    if (updateLocker(cabinet.lockers[row], update.state, receivedAt)) {
        cabinet.receivedAt = receivedAt;
        emit lockerChanged(cabinetIndex, row);
        emit cabinetChanged(cabinetIndex);
    }
    return true;
}

bool LockerService::markOffline(const QString &cabinetId)
{
    const int index = findCabinet(cabinetId);
    const auto *current = cabinetAt(index);
    if (!current) {
        return false;
    }
    if (current->connection != ConnectionState::Offline) {
        auto &cabinet = inventory[index];
        cabinet.connection = ConnectionState::Offline;
        cabinet.snapshotSynchronized = false;
        emit cabinetChanged(index);
    }
    return true;
}
