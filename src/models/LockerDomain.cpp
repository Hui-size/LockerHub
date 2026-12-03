#include "LockerDomain.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <algorithm>

namespace {

QString label(const char *text)
{
    return QCoreApplication::translate("LockerDomain", text);
}

} // namespace

bool LockerState::isValid() const
{
    return (door == DoorState::Unknown || door == DoorState::Closed || door == DoorState::Open)
        && (occupancy == OccupancyState::Unknown || occupancy == OccupancyState::Empty
            || occupancy == OccupancyState::Occupied)
        && (health == LockerHealth::Unknown || health == LockerHealth::Normal || health == LockerHealth::Fault);
}

bool LockerState::operator==(const LockerState &other) const
{
    return door == other.door && occupancy == other.occupancy && health == other.health;
}

bool isCabinetId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Z][0-9]{2}\\z"));
    return pattern.match(id).hasMatch();
}

QString makeLockerId(const QString &cabinetId, int number)
{
    return QStringLiteral("%1-%2").arg(cabinetId).arg(number, 2, 10, QLatin1Char('0'));
}

bool canAllocate(const Cabinet &cabinet, const Locker &locker,
                 const QList<Parcel> &parcels, const QList<Operation> &operations)
{
    if (cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized ||
        locker.number < 1 || locker.number > cabinet.lockers.size() ||
        locker.id != cabinet.lockers.at(locker.number - 1).id ||
        locker.state.door != DoorState::Closed || locker.state.occupancy != OccupancyState::Empty ||
        locker.state.health != LockerHealth::Normal) {
        return false;
    }

    const bool hasActiveParcel = std::any_of(parcels.cbegin(), parcels.cend(), [&locker](const Parcel &parcel) {
        return parcel.lockerId == locker.id && parcel.state != ParcelState::PickedUp
            && parcel.state != ParcelState::Cancelled;
    });
    const bool hasUnfinishedOperation = std::any_of(operations.cbegin(), operations.cend(),
        [&locker](const Operation &operation) {
            return operation.lockerId == locker.id && operation.state != OperationState::Succeeded
                && operation.state != OperationState::Failed;
        });
    return !hasActiveParcel && !hasUnfinishedOperation;
}

QString lockerSizeText(LockerSize value)
{
    switch (value) {
    case LockerSize::Small: return label(QT_TRANSLATE_NOOP("LockerDomain", "小型"));
    case LockerSize::Medium: return label(QT_TRANSLATE_NOOP("LockerDomain", "中型"));
    case LockerSize::Large: return label(QT_TRANSLATE_NOOP("LockerDomain", "大型"));
    }
    return {};
}

QString doorStateText(DoorState value)
{
    switch (value) {
    case DoorState::Closed: return label(QT_TRANSLATE_NOOP("LockerDomain", "关闭"));
    case DoorState::Open: return label(QT_TRANSLATE_NOOP("LockerDomain", "开启"));
    case DoorState::Unknown: return label(QT_TRANSLATE_NOOP("LockerDomain", "未知"));
    }
    return {};
}

QString occupancyStateText(OccupancyState value)
{
    switch (value) {
    case OccupancyState::Empty: return label(QT_TRANSLATE_NOOP("LockerDomain", "空闲"));
    case OccupancyState::Occupied: return label(QT_TRANSLATE_NOOP("LockerDomain", "占用"));
    case OccupancyState::Unknown: return label(QT_TRANSLATE_NOOP("LockerDomain", "未知"));
    }
    return {};
}

QString lockerHealthText(LockerHealth value)
{
    switch (value) {
    case LockerHealth::Normal: return label(QT_TRANSLATE_NOOP("LockerDomain", "正常"));
    case LockerHealth::Fault: return label(QT_TRANSLATE_NOOP("LockerDomain", "故障"));
    case LockerHealth::Unknown: return label(QT_TRANSLATE_NOOP("LockerDomain", "未知"));
    }
    return {};
}

QString connectionStateText(ConnectionState value)
{
    switch (value) {
    case ConnectionState::Online: return label(QT_TRANSLATE_NOOP("LockerDomain", "在线"));
    case ConnectionState::Offline: return label(QT_TRANSLATE_NOOP("LockerDomain", "离线"));
    case ConnectionState::Unknown: return label(QT_TRANSLATE_NOOP("LockerDomain", "未知"));
    }
    return {};
}

QString receivedAtText(const QDateTime &value)
{
    return value.isValid() ? value.toLocalTime().toString(QStringLiteral("MM-dd HH:mm:ss"))
                           : label(QT_TRANSLATE_NOOP("LockerDomain", "暂无上报"));
}
