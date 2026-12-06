#ifndef LOCKERHUB_LOCKERREPOSITORY_H
#define LOCKERHUB_LOCKERREPOSITORY_H

#include "../models/LockerDomain.h"

#include <QCoreApplication>
#include <QVariantList>
#include <QSet>
#include <QStringList>
#include <functional>
#include <optional>

class DatabaseManager;
class QSqlQuery;

struct CachedCabinet
{
    QString id;
    QDateTime lastSeenAt;
};

struct CachedLocker
{
    QString id;
    LockerState state;
    QDateTime receivedAt;
};

struct ParcelRecord
{
    Parcel parcel;
    QDateTime createdAt;
};

struct ParcelReview
{
    QString parcelId;
    QString cabinetId;
    QString lockerId;
};

struct OperationRecord
{
    Operation operation;
    QString parcelId;
    QString kind;
    QDateTime createdAt;
    QDateTime updatedAt;
    QString error;
};

struct AuditRecord
{
    QString operationId;
    QString cabinetId;
    QString lockerId;
    QString action;
    QString result;
    QDateTime createdAt;
    QString detail;
};

struct OperationalRecord
{
    QDateTime time;
    QString parcelId;
    QString cabinetId;
    QString lockerId;
    QString action;
    QString status;
    QString detail;
    QString operationId;
    QDateTime depositedAt;
    QDateTime pickedAt;
};

struct StatisticsParcel
{
    QString id;
    QString lockerId;
    bool inCabinet;
    QDateTime depositedAt;
    QDateTime pickedAt;
    QDateTime expiresAt;
};

struct AlarmRecord
{
    QString id;
    QString cabinetId;
    QString lockerId;
    QString code;
    QString severity;
    QString status;
    QDateTime firstAt;
    QDateTime lastAt;
    QDateTime confirmedAt;
    QDateTime resolvedAt;
    QString note;
};

enum class CommandPurpose { Maintenance, Deposit, Pickup };

struct LockerCommand
{
    QString id;
    QString cabinetId;
    QString lockerId;
    QString sessionId;
    QString action;
    CommandPurpose purpose = CommandPurpose::Maintenance;
};

struct DepositReceipt
{
    QString parcelId;
    QString code;
};

enum class ReviewDecision { Keep, Succeed, Fail, ReleaseMaintenance };

struct UncertainOperation
{
    QString id, cabinet, locker, parcel, kind, request, action, error;
    QDateTime updatedAt;
};

class LockerRepository
{
    Q_DECLARE_TR_FUNCTIONS(LockerRepository)

public:
    explicit LockerRepository(const DatabaseManager &manager);

    QString errorText() const { return lastError; }

    bool saveCabinetCache(const Cabinet &cabinet);
    bool readCabinetCache(const QString &id, std::optional<CachedCabinet> &out);
    bool readLockerCache(const QString &id, std::optional<CachedLocker> &out);

    bool insertParcel(const ParcelRecord &record);
    bool parcelExists(const QString &id, bool &exists);
    bool readParcels(QList<ParcelRecord> &out);
    bool updateParcelState(const QString &id, ParcelState expected, ParcelState target);
    bool removeTerminalParcel(const QString &id);

    bool insertOperation(const OperationRecord &record);
    bool readOperations(QList<OperationRecord> &out);
    bool updateOperationStage(const QString &id, OperationState expected,
                              OperationState target, const QDateTime &now);
    bool removeTerminalOperation(const QString &id);

    bool appendAudit(const AuditRecord &record);
    bool readAudit(QList<AuditRecord> &out);
    bool readOperationalRecords(bool audit, QList<OperationalRecord> &out);
    bool readStatisticsParcels(const QDateTime &start, QList<StatisticsParcel> &out);

    bool saveAlarm(const AlarmRecord &record);
    bool readAlarms(QList<AlarmRecord> &out);
    bool removeResolvedAlarm(const QString &id);

    bool reserveDeposit(const Cabinet &cabinet, const QString &lockerId, const QString &parcelId,
                        const QString &operationId, const QDateTime &now);
    bool releaseUnsentReservation(const QString &operationId, const QString &reason, const QDateTime &now);
    bool recoverUnfinished(const QDateTime &now, int &count);
    bool beginMaintenance(const LockerCommand &command, const QDateTime &now,
                          const QDateTime &deadline);
    bool beginParcelCommand(const LockerCommand &command, const QDateTime &now, const QDateTime &deadline);
    bool setCommandPhase(const LockerCommand &command, OperationState expected,
                             OperationState phase, const QDateTime &now, const QDateTime &deadline,
                             const QString &reason = {}, bool receivedAck = false);
    bool findPickup(const QString &code, const QDateTime &now, std::optional<Parcel> &out);
    bool reservePickup(const Parcel &parcel, const QString &cabinetId, const QString &code,
                       const QString &operationId, const QDateTime &now);
    bool completePickup(const LockerCommand &command, const QDateTime &now);
    bool completeDeposit(const LockerCommand &command, const QDateTime &now, DepositReceipt &out);
    bool countPendingReview(int &count);
    bool readUncertainOperations(QList<UncertainOperation> &out);
    bool resolveUncertain(const UncertainOperation &entry, ReviewDecision decision,
                          const QString &auditDetail, DepositReceipt &receipt);
    bool countParcelsForReview(int &count);
    bool readParcelsForReview(QList<ParcelReview> &out);
    bool discardReviewParcel(const ParcelReview &entry, const QDateTime &now, QString &operationId);
    bool readPendingReviewClears(QList<LockerCommand> &out);
    bool confirmReviewClear(const LockerCommand &command, bool &confirmed);
    bool readAllocationHolds(QSet<QString> &out);
    bool reconcileEmptyStoredParcels(const QString &cabinetId, const QStringList &emptyLockers,
                                     const QDateTime &now, QStringList &conflicts);

private:
    bool queryRows(const QString &sql, const QVariantList &values,
                   const std::function<void(const QSqlQuery &)> &consume);
    bool execute(const QString &sql, const QVariantList &values = {}, bool requireChange = false);
    bool transaction(const std::function<bool()> &work);
    bool fail(const QString &message);
    bool queryPrepared(QSqlQuery &query, const QString &sql, const QVariantList &values);
    bool finishParcelOperation(const LockerCommand &command, const QDateTime &now,
                               const QString &auditAction, const QString &auditDetail);
    bool storeDeposit(DepositReceipt &receipt, const QDateTime &now, const QString &expectedState);
    bool recordCommandSent(const LockerCommand &command, const QDateTime &now);
    bool markForReview(const QString &operationId, const QString &parcelId, const QDateTime &now,
                       const QString &reason);

    const DatabaseManager &manager;
    QString lastError;
};

#endif
