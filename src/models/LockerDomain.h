#ifndef LOCKERHUB_LOCKERDOMAIN_H
#define LOCKERHUB_LOCKERDOMAIN_H

#include <QDateTime>
#include <QList>
#include <QPointF>
#include <QString>

enum class ConnectionState { Unknown, Online, Offline };
enum class DoorState { Unknown, Closed, Open };
enum class OccupancyState { Unknown, Empty, Occupied };
enum class LockerHealth { Unknown, Normal, Fault };
enum class LockerSize { Small, Medium, Large };
enum class ParcelState { PendingDeposit, Stored, PendingPickup, PickedUp, ReconcileRequired, Cancelled };
enum class OperationState { Reserved, Sent, Acked, WaitClose, Succeeded, Failed, Uncertain };

struct LockerState
{
    DoorState door = DoorState::Unknown;
    OccupancyState occupancy = OccupancyState::Unknown;
    LockerHealth health = LockerHealth::Unknown;

    bool isValid() const;
    bool operator==(const LockerState &other) const;
};

struct Locker
{
    QString id;
    int number;
    LockerSize size;
    LockerState state;
    QDateTime receivedAt;
};

struct Cabinet
{
    QString id;
    QString location;
    QPointF mapPosition;
    QList<Locker> lockers;
    ConnectionState connection = ConnectionState::Unknown;
    bool snapshotSynchronized = false;
    QDateTime receivedAt;
};

struct Parcel
{
    QString id;
    QString lockerId;
    ParcelState state = ParcelState::PendingDeposit;
};

struct Operation
{
    QString id;
    QString lockerId;
    OperationState state = OperationState::Reserved;
};

struct LockerUpdate
{
    QString lockerId;
    LockerState state;
};

bool isCabinetId(const QString &id);
QString makeLockerId(const QString &cabinetId, int number);
bool canAllocate(const Cabinet &cabinet, const Locker &locker,
                 const QList<Parcel> &parcels, const QList<Operation> &operations);

QString lockerSizeText(LockerSize value);
QString doorStateText(DoorState value);
QString occupancyStateText(OccupancyState value);
QString lockerHealthText(LockerHealth value);
QString connectionStateText(ConnectionState value);
QString receivedAtText(const QDateTime &value);

#endif
