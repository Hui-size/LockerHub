#include "AlarmService.h"

#include "LockerService.h"

#include <QUuid>
#include <algorithm>

namespace {
QString key(const QString &cabinet, const QString &locker, const QString &code)
{
    return cabinet + '/' + locker + '/' + code;
}
}

AlarmService::AlarmService(LockerService *lockers, LockerRepository *repository, QObject *parent)
    : QObject(parent), lockers(lockers), repository(repository)
{
    QList<AlarmRecord> saved;
    if (repository && repository->readAlarms(saved)) {
        for (const auto &record : saved) {
            if (record.status == "ACTIVE" || record.status == "CONFIRMED")
                active.insert(key(record.cabinetId, record.lockerId, record.code), record);
        }
    }
    connect(lockers, &LockerService::cabinetChanged, this, &AlarmService::observeCabinet);
}

bool AlarmService::persist(const AlarmRecord &record)
{
    if (!repository || !repository->saveAlarm(record)) {
        writeError = repository ? tr("告警保存失败：%1").arg(repository->errorText())
                                : tr("数据库不可用，告警仅保留在当前会话。");
        return false;
    }
    writeError.clear();
    return true;
}

void AlarmService::raise(const QString &cabinet, const QString &locker, const QString &code, const QString &reason)
{
    const auto issue = key(cabinet, locker, code);
    const auto now = QDateTime::currentDateTimeUtc();
    auto record = active.value(issue, {QUuid::createUuid().toString(QUuid::WithoutBraces), cabinet, locker,
                                       code, QStringLiteral("WARN"), QStringLiteral("ACTIVE"), now, now, {}, {}, reason});
    record.lastAt = qMax(record.lastAt, now);
    persist(record);
    active.insert(issue, record);
    emit changed();
}

void AlarmService::resolve(const QString &cabinet, const QString &locker, const QString &code)
{
    const auto issue = key(cabinet, locker, code);
    const auto found = active.constFind(issue);
    if (found == active.cend())
        return;
    auto record = *found;
    record.resolvedAt = qMax(record.lastAt, QDateTime::currentDateTimeUtc());
    record.status = QStringLiteral("RESOLVED");
    if (persist(record) || !repository)
        active.remove(issue);
    emit changed();
}

bool AlarmService::confirm(const QString &id, const QString &note)
{
    for (auto it = active.begin(); it != active.end(); ++it) {
        if (it->id != id || it->status != "ACTIVE")
            continue;
        auto record = *it;
        record.status = QStringLiteral("CONFIRMED");
        record.confirmedAt = qMax(record.firstAt, QDateTime::currentDateTimeUtc());
        if (!note.trimmed().isEmpty())
            record.note += tr("\n确认备注：%1").arg(note.trimmed());
        const bool saved = persist(record);
        if (saved)
            *it = record;
        emit changed();
        return saved;
    }
    return false;
}

QList<AlarmRecord> AlarmService::records(QString &error)
{
    QList<AlarmRecord> rows;
    error = writeError;
    if (!repository || !repository->readAlarms(rows)) {
        error = repository ? tr("告警读取失败：%1").arg(repository->errorText())
                           : tr("数据库不可用，历史告警无法读取。");
        rows = active.values();
    } else {
        for (auto &row : rows) {
            const auto cached = active.constFind(key(row.cabinetId, row.lockerId, row.code));
            if (cached != active.cend() && cached->id == row.id)
                row = *cached;
        }
        for (const auto &record : active) {
            if (std::none_of(rows.cbegin(), rows.cend(), [&](const auto &row) { return row.id == record.id; }))
                rows.append(record);
        }
    }
    std::sort(rows.begin(), rows.end(), [](const auto &left, const auto &right) { return left.lastAt > right.lastAt; });
    return rows;
}

QStringList AlarmService::openLockers(const QString &code) const
{
    QStringList ids;
    for (const auto &entry : active) {
        if (entry.code == code && !entry.lockerId.isEmpty())
            ids.append(entry.lockerId);
    }
    ids.sort();
    return ids;
}

void AlarmService::observeCabinet(int index)
{
    const auto *cabinet = lockers->cabinetAt(index);
    if (!cabinet)
        return;
    const auto code = QStringLiteral("cabinet_offline");
    if (cabinet->connection == ConnectionState::Offline && !active.contains(key(cabinet->id, {}, code)))
        raise(cabinet->id, {}, code, tr("柜机连接中断或心跳超时"));
    else if (cabinet->connection == ConnectionState::Online && cabinet->snapshotSynchronized)
        resolve(cabinet->id, {}, code);
}
