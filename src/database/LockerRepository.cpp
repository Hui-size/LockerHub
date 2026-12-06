#include "LockerRepository.h"
#include "DatabaseManager.h"

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUuid>
#include <algorithm>

namespace {

const QStringList doors{"UNKNOWN", "CLOSED", "OPEN"};
const QStringList occupancies{"UNKNOWN", "EMPTY", "OCCUPIED"};
const QStringList health{"UNKNOWN", "NORMAL", "FAULT"};
const QStringList parcelStates{
    "PENDING_DEPOSIT", "STORED", "PENDING_PICKUP", "PICKED_UP", "RECONCILE_REQUIRED", "CANCELLED"
};
const QStringList operationStates{"RESERVED", "SENT", "ACKED", "WAIT_CLOSE", "SUCCEEDED", "FAILED", "UNCERTAIN"};

template<class Enum>
QString encode(Enum value, const QStringList &codes)
{
    return codes.value(static_cast<int>(value));
}

template<class Enum>
Enum decode(const QString &value, const QStringList &codes)
{
    return static_cast<Enum>(codes.indexOf(value));
}

QDateTime readTime(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODate).toUTC();
}

QString writeTime(const QDateTime &value)
{
    return value.isValid() ? value.toUTC().toString(Qt::ISODateWithMs) : QString();
}

QString nullableId(const QString &value)
{
    return value.isEmpty() ? QString() : value;
}

QByteArray pickupHash(const QByteArray &salt, const QString &code)
{
    return QCryptographicHash::hash(salt + code.toLatin1(), QCryptographicHash::Sha256);
}

bool equalHash(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size())
        return false;

    unsigned char difference = 0;
    for (qsizetype index = 0; index < left.size(); ++index)
        difference |= static_cast<unsigned char>(left.at(index) ^ right.at(index));
    return difference == 0;
}

bool isForwardStage(OperationState from, OperationState to)
{
    return (from == OperationState::Reserved && to == OperationState::Sent)
        || (from == OperationState::Sent && to == OperationState::Acked)
        || (from == OperationState::Acked && to == OperationState::WaitClose);
}

} // namespace

LockerRepository::LockerRepository(const DatabaseManager &manager)
    : manager(manager)
{
}

bool LockerRepository::fail(const QString &message)
{
    lastError = message;
    return false;
}

bool LockerRepository::queryPrepared(QSqlQuery &query, const QString &sql, const QVariantList &values)
{
    if (!manager.isReady()) {
        return fail(tr("数据库未就绪"));
    }
    if (!query.prepare(sql)) {
        return fail(tr("无法准备数据库查询：%1").arg(query.lastError().text()));
    }
    for (const auto &value : values) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        return fail(tr("数据库操作失败：%1").arg(query.lastError().text()));
    }
    lastError.clear();
    return true;
}

bool LockerRepository::queryRows(const QString &sql, const QVariantList &values,
                                 const std::function<void(const QSqlQuery &)> &consume)
{
    if (!manager.isReady()) {
        return fail(tr("数据库未就绪"));
    }
    QSqlQuery query(QSqlDatabase::database(manager.connectionName(), false));
    if (!queryPrepared(query, sql, values)) {
        return false;
    }
    while (query.next()) {
        consume(query);
    }
    return !query.lastError().isValid()
        || fail(tr("读取数据库记录失败：%1").arg(query.lastError().text()));
}

bool LockerRepository::execute(const QString &sql, const QVariantList &values, bool requireChange)
{
    if (!manager.isReady()) {
        return fail(tr("数据库未就绪"));
    }
    QSqlQuery query(QSqlDatabase::database(manager.connectionName(), false));
    if (!queryPrepared(query, sql, values)) {
        return false;
    }
    return !requireChange || query.numRowsAffected() == 1
        || fail(tr("记录不存在、当前状态已改变，或记录仍受保护"));
}

bool LockerRepository::transaction(const std::function<bool()> &work)
{
    if (!execute(QStringLiteral("BEGIN IMMEDIATE"))) {
        return false;
    }
    if (work() && execute(QStringLiteral("COMMIT"))) {
        return true;
    }
    const QString cause = lastError;
    if (!execute(QStringLiteral("ROLLBACK"))) {
        return fail(tr("%1。事务回滚失败：%2").arg(cause, lastError));
    }
    return fail(cause);
}

bool LockerRepository::saveCabinetCache(const Cabinet &cabinet)
{
    if (cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized ||
        !cabinet.receivedAt.isValid()) {
        return fail(tr("只缓存已同步的柜机上报"));
    }
    return transaction([&] {
        if (!execute("UPDATE cabinets SET last_seen_at=? WHERE id=?",
                     {writeTime(cabinet.receivedAt), cabinet.id}, true)) {
            return false;
        }
        for (const auto &locker : cabinet.lockers) {
            if (!locker.receivedAt.isValid() || !locker.state.isValid()) {
                return fail(tr("格口上报无效：%1").arg(locker.id));
            }
            if (!execute("UPDATE lockers SET last_door=?, last_occupancy=?, last_health=?, updated_at=? "
                         "WHERE id=? AND cabinet_id=?",
                         {encode(locker.state.door, doors), encode(locker.state.occupancy, occupancies),
                          encode(locker.state.health, health), writeTime(locker.receivedAt), locker.id,
                          cabinet.id}, true)) {
                return false;
            }
        }
        return true;
    });
}

bool LockerRepository::readCabinetCache(const QString &id, std::optional<CachedCabinet> &out)
{
    std::optional<CachedCabinet> found;
    if (!queryRows("SELECT id,last_seen_at FROM cabinets WHERE id=? AND last_seen_at IS NOT NULL",
                   {id}, [&](const QSqlQuery &row) {
        found = CachedCabinet{row.value(0).toString(), readTime(row.value(1))};
    })) {
        return false;
    }
    if (found && !found->lastSeenAt.isValid()) {
        return fail(tr("柜机缓存时间无效"));
    }
    out = found;
    return true;
}

bool LockerRepository::readLockerCache(const QString &id, std::optional<CachedLocker> &out)
{
    std::optional<CachedLocker> found;
    if (!queryRows("SELECT id,last_door,last_occupancy,last_health,updated_at "
                   "FROM lockers WHERE id=? AND updated_at IS NOT NULL", {id}, [&](const QSqlQuery &row) {
        found = CachedLocker{row.value(0).toString(),
            {decode<DoorState>(row.value(1).toString(), doors),
             decode<OccupancyState>(row.value(2).toString(), occupancies),
             decode<LockerHealth>(row.value(3).toString(), health)},
            readTime(row.value(4))};
    })) {
        return false;
    }
    if (found && (!found->state.isValid() || !found->receivedAt.isValid())) {
        return fail(tr("格口缓存状态或时间无效"));
    }
    out = found;
    return true;
}

bool LockerRepository::insertParcel(const ParcelRecord &record)
{
    if (record.parcel.id.trimmed().isEmpty() || !record.createdAt.isValid()) {
        return fail(tr("包裹编号或创建时间无效"));
    }
    return execute("INSERT INTO parcels(id,locker_id,status,created_at) VALUES (?,?,?,?)",
        {record.parcel.id, record.parcel.lockerId, encode(record.parcel.state, parcelStates),
         writeTime(record.createdAt)});
}

bool LockerRepository::parcelExists(const QString &id, bool &exists)
{
    exists = false;
    return queryRows("SELECT 1 FROM parcels WHERE id=?", {id}, [&](const QSqlQuery &) { exists = true; });
}

bool LockerRepository::readParcels(QList<ParcelRecord> &out)
{
    QList<ParcelRecord> found;
    if (!queryRows("SELECT id,locker_id,status,created_at FROM parcels ORDER BY created_at,id",
                   {}, [&](const QSqlQuery &row) {
        found.append({{row.value(0).toString(), row.value(1).toString(),
                       decode<ParcelState>(row.value(2).toString(), parcelStates)}, readTime(row.value(3))});
    })) {
        return false;
    }
    out = found;
    return true;
}

bool LockerRepository::updateParcelState(const QString &id, ParcelState expected, ParcelState target)
{
    return execute("UPDATE parcels SET status=? WHERE id=? AND status=?",
        {encode(target, parcelStates), id, encode(expected, parcelStates)}, true);
}

bool LockerRepository::removeTerminalParcel(const QString &id)
{
    return execute("DELETE FROM parcels WHERE id=? AND status IN ('PICKED_UP','CANCELLED')", {id}, true);
}

bool LockerRepository::insertOperation(const OperationRecord &record)
{
    if (record.operation.id.trimmed().isEmpty() || record.kind.trimmed().isEmpty() ||
        !record.createdAt.isValid() || !record.updatedAt.isValid()) {
        return fail(tr("操作编号、类型或时间无效"));
    }
    return execute("INSERT INTO operations(id,parcel_id,locker_id,kind,status,created_at,updated_at,error) "
                   "VALUES (?,?,?,?,?,?,?,?)",
        {record.operation.id, nullableId(record.parcelId), record.operation.lockerId, record.kind,
         encode(record.operation.state, operationStates), writeTime(record.createdAt),
         writeTime(record.updatedAt), record.error});
}

bool LockerRepository::readOperations(QList<OperationRecord> &out)
{
    QList<OperationRecord> found;
    if (!queryRows("SELECT id,locker_id,status,parcel_id,kind,created_at,updated_at,error "
                   "FROM operations ORDER BY created_at,id", {}, [&](const QSqlQuery &row) {
        found.append({{row.value(0).toString(), row.value(1).toString(),
                       decode<OperationState>(row.value(2).toString(), operationStates)},
                      row.value(3).toString(), row.value(4).toString(),
                      readTime(row.value(5)), readTime(row.value(6)), row.value(7).toString()});
    })) {
        return false;
    }
    out = found;
    return true;
}

bool LockerRepository::updateOperationStage(const QString &id, OperationState expected,
                                            OperationState target, const QDateTime &now)
{
    if (!now.isValid() || !isForwardStage(expected, target)) {
        return fail(tr("操作阶段转换或时间无效"));
    }
    return execute("UPDATE operations SET status=?,updated_at=? WHERE id=? AND status=?",
        {encode(target, operationStates), writeTime(now), id, encode(expected, operationStates)}, true);
}

bool LockerRepository::removeTerminalOperation(const QString &id)
{
    return execute("DELETE FROM operations WHERE id=? AND status IN ('SUCCEEDED','FAILED')", {id}, true);
}

bool LockerRepository::appendAudit(const AuditRecord &record)
{
    if (!record.createdAt.isValid()) {
        return fail(tr("审计记录时间无效"));
    }
    return execute("INSERT INTO operation_logs(operation_id,cabinet_id,locker_id,action,result,created_at,detail) "
                   "VALUES (?,?,?,?,?,?,?)",
        {nullableId(record.operationId), record.cabinetId, nullableId(record.lockerId),
         record.action, record.result, writeTime(record.createdAt), record.detail});
}

bool LockerRepository::readAudit(QList<AuditRecord> &out)
{
    QList<AuditRecord> found;
    if (!queryRows("SELECT operation_id,cabinet_id,locker_id,action,result,created_at,detail "
                   "FROM operation_logs ORDER BY id", {}, [&](const QSqlQuery &row) {
        found.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                      row.value(3).toString(), row.value(4).toString(),
                      readTime(row.value(5)), row.value(6).toString()});
    })) {
        return false;
    }
    out = found;
    return true;
}

bool LockerRepository::readOperationalRecords(bool audit, QList<OperationalRecord> &out)
{
    QList<OperationalRecord> rows;
    const auto sql = audit
        ? QStringLiteral("SELECT a.created_at,o.parcel_id,a.cabinet_id,a.locker_id,"
                          "CASE WHEN o.kind='MAINTENANCE' AND a.action='open_door' THEN 'MAINTENANCE_OPEN' "
                          "WHEN o.kind='MAINTENANCE' AND a.action='close_door' THEN 'MAINTENANCE_CLOSE' "
                          "ELSE a.action END,a.result,"
                          "a.detail,a.operation_id,NULL,NULL FROM operation_logs a "
                          "LEFT JOIN operations o ON o.id=a.operation_id ORDER BY a.created_at DESC,a.id DESC")
        : QStringLiteral("SELECT p.created_at,p.id,l.cabinet_id,p.locker_id,NULL,p.status,"
                          "NULL,NULL,p.deposited_at,p.picked_at FROM parcels p "
                          "JOIN lockers l ON l.id=p.locker_id ORDER BY p.created_at DESC,p.id");
    if (!queryRows(sql, {}, [&](const QSqlQuery &row) {
        rows.append({readTime(row.value(0)), row.value(1).toString(), row.value(2).toString(),
                     row.value(3).toString(), row.value(4).toString(), row.value(5).toString(),
                     row.value(6).toString(), row.value(7).toString(), readTime(row.value(8)), readTime(row.value(9))});
    })) {
        return false;
    }
    out = std::move(rows);
    return true;
}

bool LockerRepository::readStatisticsParcels(const QDateTime &start, QList<StatisticsParcel> &out)
{
    QList<StatisticsParcel> rows;
    const auto startUtc = start.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
    if (!queryRows("SELECT id,locker_id,status IN ('STORED','PENDING_PICKUP','RECONCILE_REQUIRED'),"
                   "deposited_at,picked_at,code_expires_at FROM parcels "
                   "WHERE deposited_at>=? OR picked_at>=? OR "
                   "(deposited_at IS NOT NULL AND status IN ('STORED','PENDING_PICKUP','RECONCILE_REQUIRED')) "
                   "ORDER BY deposited_at,id", {startUtc, startUtc}, [&](const QSqlQuery &row) {
        rows.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toBool(),
                     readTime(row.value(3)), readTime(row.value(4)), readTime(row.value(5))});
    })) {
        return false;
    }
    out = std::move(rows);
    return true;
}

bool LockerRepository::saveAlarm(const AlarmRecord &record)
{
    if (record.id.trimmed().isEmpty() || !record.firstAt.isValid() || !record.lastAt.isValid() ||
        record.lastAt < record.firstAt) {
        return fail(tr("告警编号或时间无效"));
    }
    return execute("INSERT INTO alarms(id,cabinet_id,locker_id,code,severity,status,first_at,last_at,"
                   "confirmed_at,resolved_at,note) VALUES (?,?,?,?,?,?,?,?,?,?,?) "
                   "ON CONFLICT(id) DO UPDATE SET severity=excluded.severity,status=excluded.status,"
                   "last_at=excluded.last_at,confirmed_at=excluded.confirmed_at,"
                   "resolved_at=excluded.resolved_at,note=excluded.note "
                   "WHERE alarms.cabinet_id=excluded.cabinet_id AND alarms.locker_id IS excluded.locker_id "
                   "AND alarms.code=excluded.code",
        {record.id, record.cabinetId, nullableId(record.lockerId), record.code, record.severity, record.status,
         writeTime(record.firstAt), writeTime(record.lastAt), writeTime(record.confirmedAt),
         writeTime(record.resolvedAt), record.note}, true);
}

bool LockerRepository::readAlarms(QList<AlarmRecord> &out)
{
    QList<AlarmRecord> found;
    if (!queryRows("SELECT id,cabinet_id,locker_id,code,severity,status,first_at,last_at,"
                   "confirmed_at,resolved_at,note FROM alarms ORDER BY first_at,id",
                   {}, [&](const QSqlQuery &row) {
        found.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                      row.value(3).toString(), row.value(4).toString(), row.value(5).toString(),
                      readTime(row.value(6)), readTime(row.value(7)), readTime(row.value(8)),
                      readTime(row.value(9)), row.value(10).toString()});
    })) {
        return false;
    }
    out = found;
    return true;
}

bool LockerRepository::removeResolvedAlarm(const QString &id)
{
    return execute("DELETE FROM alarms WHERE id=? AND resolved_at IS NOT NULL", {id}, true);
}

bool LockerRepository::reserveDeposit(const Cabinet &cabinet, const QString &lockerId, const QString &parcelId,
                                      const QString &operationId, const QDateTime &now)
{
    if (!now.isValid() || parcelId.trimmed().isEmpty() || operationId.trimmed().isEmpty()) {
        return fail(tr("预留请求缺少编号或有效时间"));
    }
    const auto locker = std::find_if(cabinet.lockers.cbegin(), cabinet.lockers.cend(),
                                    [&](const Locker &entry) { return entry.id == lockerId; });
    if (locker == cabinet.lockers.cend() || !canAllocate(cabinet, *locker, {}, {})) {
        return fail(tr("格口当前不可分配"));
    }

    // 在线条件取自服务快照，事务中的部分唯一索引负责拦截并发预留。
    return transaction([&] {
        return insertParcel({{parcelId, lockerId, ParcelState::PendingDeposit}, now})
            && insertOperation({{operationId, lockerId, OperationState::Reserved}, parcelId, "DEPOSIT", now, now, {}})
            && appendAudit({operationId, cabinet.id, lockerId, "RESERVE_DEPOSIT", "RESERVED", now, {}});
    });
}

bool LockerRepository::releaseUnsentReservation(const QString &operationId, const QString &reason,
                                                const QDateTime &now)
{
    if (!now.isValid() || reason.trimmed().isEmpty()) {
        return fail(tr("释放预留需要原因和有效时间"));
    }
    return transaction([&] {
        QString parcelId, lockerId, cabinetId, kind;
        if (!queryRows("SELECT o.parcel_id,o.locker_id,l.cabinet_id,o.kind FROM operations o "
                       "JOIN lockers l ON l.id=o.locker_id WHERE o.id=? AND o.kind IN ('DEPOSIT','PICKUP') "
                       "AND o.status='RESERVED'",
                       {operationId}, [&](const QSqlQuery &row) {
            parcelId = row.value(0).toString();
            lockerId = row.value(1).toString();
            cabinetId = row.value(2).toString();
            kind = row.value(3).toString();
        })) {
            return false;
        }
        if (parcelId.isEmpty()) {
            return fail(tr("仅可释放尚未发送的业务预留"));
        }
        const bool pickup = kind == "PICKUP";
        return updateParcelState(parcelId, pickup ? ParcelState::PendingPickup : ParcelState::PendingDeposit,
                                 pickup ? ParcelState::Stored : ParcelState::Cancelled)
            && execute("UPDATE operations SET status='FAILED',updated_at=?,error=? WHERE id=? AND status='RESERVED'",
                       {writeTime(now), reason, operationId}, true)
            && appendAudit({operationId, cabinetId, lockerId, "RELEASE_RESERVATION",
                            pickup ? "STORED" : "CANCELLED", now, reason});
    });
}

bool LockerRepository::markForReview(const QString &operationId, const QString &parcelId,
                                     const QDateTime &now, const QString &reason)
{
    if (!execute("UPDATE operations SET status='UNCERTAIN',updated_at=?,error=? WHERE id=?",
                 {writeTime(now), reason, operationId}, true)) {
        return false;
    }
    return parcelId.isEmpty() ||
        execute("UPDATE parcels SET status='RECONCILE_REQUIRED' WHERE id=? "
                "AND status IN ('PENDING_DEPOSIT','PENDING_PICKUP')", {parcelId});
}

bool LockerRepository::recoverUnfinished(const QDateTime &now, int &count)
{
    count = 0;
    if (!now.isValid()) {
        return fail(tr("恢复时钟无效"));
    }

    int recovered = 0;
    const bool ok = transaction([&] {
        struct Pending {
            QString id, parcelId, lockerId, cabinetId;
        };
        QList<Pending> pending;
        if (!queryRows("SELECT o.id,o.parcel_id,o.locker_id,l.cabinet_id FROM operations o "
                       "JOIN lockers l ON l.id=o.locker_id "
                       "WHERE o.status IN ('RESERVED','SENT','ACKED','WAIT_CLOSE') ORDER BY o.id",
                       {}, [&](const QSqlQuery &row) {
            pending.append({row.value(0).toString(), row.value(1).toString(),
                            row.value(2).toString(), row.value(3).toString()});
        })) {
            return false;
        }

        // 重启不能判定设备是否动作，保留格口占用约束并逐条记录待核对原因。
        const QString reason = tr("程序重启，等待核对");
        for (const auto &entry : pending) {
            if (!markForReview(entry.id, entry.parcelId, now, reason) ||
                !execute("UPDATE command_records SET status='UNCERTAIN',error=? "
                         "WHERE operation_id=? AND status IN ('SENT','ACKED','WAIT_CLOSE')", {reason, entry.id}) ||
                !appendAudit({entry.id, entry.cabinetId, entry.lockerId, "STARTUP_RECOVERY",
                              "UNCERTAIN", now, reason})) {
                return false;
            }
        }
        recovered = static_cast<int>(pending.size());
        return true;
    });
    if (ok) {
        count = recovered;
    }
    return ok;
}

bool LockerRepository::countParcelsForReview(int &count)
{
    return queryRows("SELECT COUNT(*) FROM parcels WHERE status='RECONCILE_REQUIRED'",
                     {}, [&](const QSqlQuery &row) { count = row.value(0).toInt(); });
}

bool LockerRepository::readParcelsForReview(QList<ParcelReview> &out)
{
    out.clear();
    return queryRows("SELECT p.id,l.cabinet_id,l.id FROM parcels p JOIN lockers l ON l.id=p.locker_id "
                     "WHERE p.status='RECONCILE_REQUIRED' ORDER BY l.cabinet_id,l.id",
                     {}, [&](const QSqlQuery &row) {
        out.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString()});
    });
}

bool LockerRepository::discardReviewParcel(const ParcelReview &entry, const QDateTime &now, QString &operationId)
{
    QString resolved;
    const bool saved = transaction([&] {
        QString status;
        QString parcelId;
        if (!queryRows("SELECT id,status,parcel_id FROM operations WHERE locker_id=? "
                       "AND status IN ('RESERVED','SENT','ACKED','WAIT_CLOSE','UNCERTAIN')",
                       {entry.lockerId}, [&](const QSqlQuery &row) {
            resolved = row.value(0).toString();
            status = row.value(1).toString();
            parcelId = row.value(2).toString();
        })) {
            return false;
        }
        if (!resolved.isEmpty() && (status != "UNCERTAIN" || parcelId != entry.parcelId))
            return fail(tr("该格口还有其他待处理操作"));

        const auto reason = tr("人工移除待核对包裹 %1，已安排清空模拟格口").arg(entry.parcelId);
        if (!execute("UPDATE parcels SET status='CANCELLED',code_hash=NULL,code_salt=NULL,code_expires_at=NULL "
                     "WHERE id=? AND locker_id=? AND status='RECONCILE_REQUIRED' "
                     "AND EXISTS (SELECT 1 FROM lockers WHERE id=? AND cabinet_id=?)",
                     {entry.parcelId, entry.lockerId, entry.lockerId, entry.cabinetId}, true)) {
            return false;
        }
        if (!resolved.isEmpty() &&
            (!execute("UPDATE operations SET status='FAILED',updated_at=?,deadline_at=NULL "
                      "WHERE id=? AND status='UNCERTAIN'", {writeTime(now), resolved}, true) ||
             !execute("UPDATE command_records SET status='FAILED' WHERE operation_id=? AND status='UNCERTAIN'",
                      {resolved}))) {
            return false;
        }
        const auto request = QUuid::createUuid().toString(QUuid::WithoutBraces);
        return execute("INSERT INTO command_records(request_id,operation_id,action,cabinet_id,locker_id,status) "
                       "VALUES (?,?,'clear_locker',?,?,'PENDING_CLEAR')",
                       {request, nullableId(resolved), entry.cabinetId, entry.lockerId})
            && appendAudit({resolved, entry.cabinetId, entry.lockerId, "DISCARD_REVIEW_PARCEL",
                            "CANCELLED", now, reason});
    });
    if (saved)
        operationId = resolved;
    return saved;
}

bool LockerRepository::readPendingReviewClears(QList<LockerCommand> &out)
{
    out.clear();
    return queryRows("SELECT request_id,cabinet_id,locker_id FROM command_records "
                     "WHERE action='clear_locker' AND status='PENDING_CLEAR'",
                     {}, [&](const QSqlQuery &row) {
        out.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                    {}, QStringLiteral("clear_locker")});
    });
}

bool LockerRepository::confirmReviewClear(const LockerCommand &command, bool &confirmed)
{
    if (!manager.isReady())
        return fail(tr("数据库未就绪"));
    QSqlQuery query(QSqlDatabase::database(manager.connectionName(), false));
    confirmed = false;
    if (!queryPrepared(query, "UPDATE command_records SET status='SUCCEEDED',session_id=? "
                       "WHERE request_id=? AND cabinet_id=? AND locker_id=? "
                       "AND action='clear_locker' AND status='PENDING_CLEAR'",
                       {command.sessionId, command.id, command.cabinetId, command.lockerId})) {
        return false;
    }
    confirmed = query.numRowsAffected() == 1;
    return true;
}

bool LockerRepository::readAllocationHolds(QSet<QString> &out)
{
    QSet<QString> held;
    if (!queryRows("SELECT locker_id FROM parcels "
                   "WHERE status IN ('PENDING_DEPOSIT','STORED','PENDING_PICKUP','RECONCILE_REQUIRED') "
                   "UNION SELECT locker_id FROM operations "
                   "WHERE status IN ('RESERVED','SENT','ACKED','WAIT_CLOSE','UNCERTAIN') "
                   "UNION SELECT locker_id FROM command_records "
                   "WHERE action='clear_locker' AND status='PENDING_CLEAR'",
                   {}, [&](const QSqlQuery &row) { held.insert(row.value(0).toString()); }))
        return false;
    out = held;
    return true;
}

bool LockerRepository::beginMaintenance(const LockerCommand &command, const QDateTime &now,
                                         const QDateTime &deadline)
{
    return transaction([&] {
        QSet<QString> held;
        if (!readAllocationHolds(held))
            return false;
        if (held.contains(command.lockerId))
            return fail(tr("格口正被业务或操作占用"));

        return insertOperation({{command.id, command.lockerId, OperationState::Sent}, {}, "MAINTENANCE",
                                now, now, {}})
            && execute("UPDATE operations SET session_id=?,deadline_at=? WHERE id=?",
                       {command.sessionId, writeTime(deadline), command.id}, true)
            && recordCommandSent(command, now);
    });
}

bool LockerRepository::beginParcelCommand(const LockerCommand &command, const QDateTime &now,
                                          const QDateTime &deadline)
{
    if (command.purpose == CommandPurpose::Maintenance)
        return fail(tr("业务命令类型无效"));
    const bool pickup = command.purpose == CommandPurpose::Pickup;
    return transaction([&] {
        return execute("UPDATE operations SET status='SENT',updated_at=?,session_id=?,deadline_at=? "
                       "WHERE id=? AND locker_id=? AND kind=? AND status='RESERVED' "
                       "AND EXISTS (SELECT 1 FROM parcels p JOIN lockers l ON l.id=p.locker_id "
                       "WHERE p.id=operations.parcel_id AND p.locker_id=operations.locker_id "
                       "AND p.status=? AND l.cabinet_id=?)",
                       {writeTime(now), command.sessionId, writeTime(deadline), command.id,
                        command.lockerId, pickup ? "PICKUP" : "DEPOSIT",
                        pickup ? "PENDING_PICKUP" : "PENDING_DEPOSIT", command.cabinetId}, true)
            && recordCommandSent(command, now);
    });
}

bool LockerRepository::recordCommandSent(const LockerCommand &command, const QDateTime &now)
{
    return execute("INSERT INTO command_records(request_id,operation_id,action,cabinet_id,locker_id,"
                   "session_id,status,sent_at) VALUES (?,?,?,?,?,?,?,?)",
                   {command.id, command.id, command.action, command.cabinetId,
                    command.lockerId, command.sessionId, "SENT", writeTime(now)})
        && appendAudit({command.id, command.cabinetId, command.lockerId, command.action, "SENT", now, {}});
}

bool LockerRepository::setCommandPhase(const LockerCommand &command, OperationState expected,
                                            OperationState phase, const QDateTime &now,
                                            const QDateTime &deadline, const QString &reason, bool receivedAck)
{
    const auto source = encode(expected, operationStates);
    const auto target = encode(phase, operationStates);
    return transaction([&] {
        if (command.purpose != CommandPurpose::Maintenance &&
            (phase == OperationState::Failed || phase == OperationState::Uncertain)) {
            const bool pickup = command.purpose == CommandPurpose::Pickup;
            const auto parcelState = phase == OperationState::Uncertain ? "RECONCILE_REQUIRED"
                : pickup ? "STORED" : "CANCELLED";
            if (!execute("UPDATE parcels SET status=? WHERE id=(SELECT parcel_id FROM operations WHERE id=?) "
                         "AND status=?", {parcelState, command.id, pickup ? "PENDING_PICKUP" : "PENDING_DEPOSIT"},
                         true))
                return false;
        }
        return execute("UPDATE operations SET status=?,updated_at=?,deadline_at=?,error=? "
                       "WHERE id=? AND session_id=? AND status=?",
                       {target, writeTime(now), deadline.isValid() ? QVariant(writeTime(deadline)) : QVariant(),
                        reason, command.id, command.sessionId, source}, true)
            && execute("UPDATE command_records SET status=?,ack_at=COALESCE(?,ack_at),error=? "
                       "WHERE request_id=? AND status=?",
                       {target, receivedAck ? QVariant(writeTime(now)) : QVariant(),
                        reason, command.id, source}, true)
            && appendAudit({command.id, command.cabinetId, command.lockerId, command.action, target, now, reason});
    });
}

bool LockerRepository::findPickup(const QString &code, const QDateTime &now, std::optional<Parcel> &out)
{
    out.reset();
    int matches = 0;
    if (!queryRows("SELECT id,locker_id,code_salt,code_hash FROM parcels WHERE status='STORED' "
                   "AND code_expires_at>? AND code_salt IS NOT NULL AND code_hash IS NOT NULL",
                   {writeTime(now)}, [&](const QSqlQuery &row) {
                       if (equalHash(pickupHash(row.value(2).toByteArray(), code), row.value(3).toByteArray())) {
                           ++matches;
                           out = Parcel{row.value(0).toString(), row.value(1).toString(), ParcelState::Stored};
                       }
                   }))
        return false;
    if (matches != 1)
        out.reset();
    return true;
}

bool LockerRepository::reservePickup(const Parcel &parcel, const QString &cabinetId, const QString &code,
                                    const QString &operationId, const QDateTime &now)
{
    return transaction([&] {
        std::optional<Parcel> verified;
        if (!findPickup(code, now, verified))
            return false;
        if (!verified || verified->id != parcel.id || verified->lockerId != parcel.lockerId)
            return fail(tr("取件资格已变化，请重新核验"));

        return updateParcelState(parcel.id, ParcelState::Stored, ParcelState::PendingPickup)
            && insertOperation({{operationId, parcel.lockerId, OperationState::Reserved}, parcel.id,
                                "PICKUP", now, now, {}})
            && appendAudit({operationId, cabinetId, parcel.lockerId, "RESERVE_PICKUP", "RESERVED", now, {}});
    });
}

bool LockerRepository::completePickup(const LockerCommand &command, const QDateTime &now)
{
    if (command.purpose != CommandPurpose::Pickup || !now.isValid())
        return fail(tr("取件完成请求无效"));
    return transaction([&] {
        return execute("UPDATE parcels SET status='PICKED_UP',picked_at=?,code_hash=NULL,code_salt=NULL,"
                       "code_expires_at=NULL WHERE status='PENDING_PICKUP' AND locker_id=? "
                       "AND id=(SELECT o.parcel_id FROM operations o JOIN lockers l ON l.id=o.locker_id "
                       "WHERE o.id=? AND o.session_id=? AND o.locker_id=parcels.locker_id AND l.cabinet_id=? "
                       "AND o.kind='PICKUP' AND o.status='WAIT_CLOSE')",
                       {writeTime(now), command.lockerId, command.id, command.sessionId, command.cabinetId}, true)
            && finishParcelOperation(command, now, "PICKUP_COMPLETED", tr("已核对柜门关闭且格口空闲"));
    });
}

bool LockerRepository::finishParcelOperation(const LockerCommand &command, const QDateTime &now,
                                            const QString &auditAction, const QString &auditDetail)
{
    return execute("UPDATE operations SET status='SUCCEEDED',updated_at=?,deadline_at=NULL,error='' "
                   "WHERE id=? AND status='WAIT_CLOSE'", {writeTime(now), command.id}, true)
        && execute("UPDATE command_records SET status='SUCCEEDED',error='' "
                   "WHERE request_id=? AND status='WAIT_CLOSE'", {command.id}, true)
        && appendAudit({command.id, command.cabinetId, command.lockerId, auditAction, "SUCCEEDED", now, auditDetail});
}

bool LockerRepository::completeDeposit(const LockerCommand &command, const QDateTime &now, DepositReceipt &out)
{
    out = {};
    if (command.purpose != CommandPurpose::Deposit || !now.isValid())
        return fail(tr("存件完成请求无效"));

    DepositReceipt receipt;
    const bool saved = transaction([&] {
        if (!queryRows("SELECT p.id FROM operations o JOIN parcels p ON p.id=o.parcel_id "
                       "JOIN lockers l ON l.id=o.locker_id WHERE o.id=? AND o.session_id=? "
                       "AND o.locker_id=? AND l.cabinet_id=? AND o.kind='DEPOSIT' AND o.status='WAIT_CLOSE' "
                       "AND p.locker_id=o.locker_id AND p.status='PENDING_DEPOSIT'",
                       {command.id, command.sessionId, command.lockerId, command.cabinetId},
                       [&](const QSqlQuery &row) { receipt.parcelId = row.value(0).toString(); }))
            return false;
        if (receipt.parcelId.isEmpty())
            return fail(tr("存件操作不在等待关门阶段"));

        return storeDeposit(receipt, now, QStringLiteral("PENDING_DEPOSIT"))
            && finishParcelOperation(command, now, "DEPOSIT_COMPLETED", tr("已核对柜门关闭且格口占用"));
    });
    if (saved)
        out = receipt;
    return saved;
}

bool LockerRepository::storeDeposit(DepositReceipt &receipt, const QDateTime &now, const QString &expectedState)
{
    // 调用方持有写事务，生成的有效取件码保持唯一。
    QList<QPair<QByteArray, QByteArray>> activeCodes;
    if (!queryRows("SELECT code_salt,code_hash FROM parcels "
                   "WHERE status IN ('STORED','PENDING_PICKUP','RECONCILE_REQUIRED') "
                   "AND code_expires_at>? AND code_salt IS NOT NULL AND code_hash IS NOT NULL",
                   {writeTime(now)}, [&](const QSqlQuery &row) {
                       activeCodes.append({row.value(0).toByteArray(), row.value(1).toByteArray()});
                   }))
        return false;

    auto *random = QRandomGenerator::system();
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto candidate = QString::number(random->bounded(1000000)).rightJustified(6, QLatin1Char('0'));
        const bool used = std::any_of(activeCodes.cbegin(), activeCodes.cend(), [&](const auto &active) {
            return equalHash(pickupHash(active.first, candidate), active.second);
        });
        if (!used) {
            receipt.code = candidate;
            break;
        }
    }
    if (receipt.code.isEmpty())
        return fail(tr("无法分配唯一取件码"));

    quint32 saltWords[4];
    random->fillRange(saltWords, 4);
    const QByteArray salt(reinterpret_cast<const char *>(saltWords), sizeof saltWords);
    const auto depositTime = writeTime(now);
    const auto expires = writeTime(now.addSecs(72 * 60 * 60));
    return execute("UPDATE parcels SET status='STORED',code_hash=?,code_salt=?,code_expires_at=?,deposited_at=? "
                   "WHERE id=? AND status=?",
                   {pickupHash(salt, receipt.code), salt, expires, depositTime, receipt.parcelId, expectedState}, true);
}

bool LockerRepository::readUncertainOperations(QList<UncertainOperation> &out)
{
    QList<UncertainOperation> rows;
    if (!queryRows("SELECT o.id,l.cabinet_id,o.locker_id,o.parcel_id,o.kind,c.request_id,c.action,o.error,o.updated_at "
                   "FROM operations o JOIN lockers l ON l.id=o.locker_id LEFT JOIN command_records c ON c.request_id=o.id "
                   "WHERE o.status='UNCERTAIN' ORDER BY o.updated_at,o.id", {}, [&](const QSqlQuery &row) {
        rows.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                     row.value(3).toString(), row.value(4).toString(), row.value(5).toString(),
                     row.value(6).toString(), row.value(7).toString(), readTime(row.value(8))});
    }))
        return false;
    out = std::move(rows);
    return true;
}

bool LockerRepository::resolveUncertain(const UncertainOperation &entry, ReviewDecision decision,
                                        const QString &auditDetail, DepositReceipt &out)
{
    out = {};
    const auto now = QDateTime::currentDateTimeUtc();
    DepositReceipt receipt;
    const bool saved = transaction([&] {
        QList<UncertainOperation> rows;
        if (!readUncertainOperations(rows))
            return false;
        const auto found = std::find_if(rows.cbegin(), rows.cend(), [&](const auto &row) {
            return row.id == entry.id && row.cabinet == entry.cabinet && row.locker == entry.locker &&
                row.parcel == entry.parcel && row.kind == entry.kind && row.request == entry.request &&
                row.action == entry.action && row.updatedAt == entry.updatedAt;
        });
        if (found == rows.cend() || auditDetail.trimmed().isEmpty())
            return fail(tr("待核对记录已变化，或缺少核对理由"));

        if (decision == ReviewDecision::Keep)
            return appendAudit({entry.id, entry.cabinet, entry.locker, "MANUAL_REVIEW", "UNCERTAIN", now, auditDetail});

        const bool unlock = decision == ReviewDecision::ReleaseMaintenance;
        if (unlock) {
            if (entry.kind != "MAINTENANCE" || !entry.parcel.isEmpty())
                return fail(tr("只能解除待核对的维护操作"));
            bool protectedLocker = false;
            if (!queryRows("SELECT EXISTS(SELECT 1 FROM parcels WHERE locker_id=? "
                           "AND status IN ('PENDING_DEPOSIT','STORED','PENDING_PICKUP','RECONCILE_REQUIRED')) "
                           "OR EXISTS(SELECT 1 FROM command_records WHERE locker_id=? "
                           "AND action='clear_locker' AND status='PENDING_CLEAR')",
                           {entry.locker, entry.locker}, [&](const QSqlQuery &row) {
                protectedLocker = row.value(0).toBool();
            }))
                return false;
            if (protectedLocker)
                return fail(tr("格口仍有包裹或待清空任务"));
        }

        const bool success = decision == ReviewDecision::Succeed;
        if (entry.kind == "DEPOSIT") {
            if (success) {
                receipt.parcelId = entry.parcel;
                if (!storeDeposit(receipt, now, QStringLiteral("RECONCILE_REQUIRED")))
                    return false;
            } else if (!updateParcelState(entry.parcel, ParcelState::ReconcileRequired, ParcelState::Cancelled)) {
                return false;
            }
        } else if (entry.kind == "PICKUP") {
            if (success) {
                if (!execute("UPDATE parcels SET status='PICKED_UP',picked_at=?,code_hash=NULL,code_salt=NULL,"
                             "code_expires_at=NULL WHERE id=? AND status='RECONCILE_REQUIRED'",
                             {writeTime(now), entry.parcel}, true))
                    return false;
            } else if (!updateParcelState(entry.parcel, ParcelState::ReconcileRequired, ParcelState::Stored)) {
                return false;
            }
        } else if (entry.kind != "MAINTENANCE") {
            return fail(tr("未知操作类型，继续保留待核对"));
        }

        const auto result = success ? QStringLiteral("SUCCEEDED") : QStringLiteral("FAILED");
        const auto commandUpdate = unlock
            ? QStringLiteral("UPDATE command_records SET status=? WHERE request_id=? "
                             "AND status IN ('SENT','ACKED','WAIT_CLOSE','UNCERTAIN')")
            : QStringLiteral("UPDATE command_records SET status=? WHERE request_id=? AND status='UNCERTAIN'");
        return execute("UPDATE operations SET status=?,updated_at=?,deadline_at=NULL WHERE id=? AND status='UNCERTAIN'",
                       {result, writeTime(now), entry.id}, true)
            && (entry.request.isEmpty() || execute(commandUpdate, {result, entry.request}, !unlock))
            && appendAudit({entry.id, entry.cabinet, entry.locker,
                            unlock ? QStringLiteral("MANUAL_MAINTENANCE_UNLOCK") : QStringLiteral("MANUAL_REVIEW"),
                            unlock ? QStringLiteral("RELEASED") : result, now, auditDetail});
    });
    if (saved)
        out = receipt;
    return saved;
}

bool LockerRepository::reconcileEmptyStoredParcels(const QString &cabinetId,
                                                   const QStringList &emptyLockers, const QDateTime &now,
                                                   QStringList &conflicts)
{
    conflicts.clear();
    if (emptyLockers.isEmpty())
        return true;
    if (!now.isValid())
        return fail(tr("包裹核对时间无效"));

    // 空传感器可能是正常存取件阶段，只核对已经完成入柜的包裹。
    QStringList found;
    const bool saved = transaction([&] {
        for (const auto &lockerId : emptyLockers) {
            QString parcelId;
            if (!queryRows("SELECT p.id FROM parcels p JOIN lockers l ON l.id=p.locker_id "
                           "WHERE l.cabinet_id=? AND l.id=? AND p.status='STORED'",
                           {cabinetId, lockerId}, [&](const QSqlQuery &row) {
                parcelId = row.value(0).toString();
            })) {
                return false;
            }

            if (!parcelId.isEmpty() &&
                (!updateParcelState(parcelId, ParcelState::Stored, ParcelState::ReconcileRequired) ||
                 !appendAudit({{}, cabinetId, lockerId, "OCCUPANCY_CONFLICT", "RECONCILE_REQUIRED",
                               now, tr("已入柜包裹对应的传感器上报空闲")}))) {
                return false;
            }
            if (!parcelId.isEmpty())
                found.append(lockerId);
        }
        return true;
    });
    if (saved)
        conflicts = std::move(found);
    return saved;
}

bool LockerRepository::countPendingReview(int &count)
{
    int found = 0;
    if (!queryRows("SELECT COUNT(*) FROM operations WHERE status='UNCERTAIN'",
                   {}, [&](const QSqlQuery &row) { found = row.value(0).toInt(); })) {
        return false;
    }
    count = found;
    return true;
}
