#include "DatabaseManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

namespace {

constexpr int SchemaVersion = 1;

QString sizeCode(LockerSize size)
{
    switch (size) {
    case LockerSize::Small: return QStringLiteral("S");
    case LockerSize::Medium: return QStringLiteral("M");
    case LockerSize::Large: return QStringLiteral("L");
    }
    return {};
}

} // namespace

DatabaseManager::~DatabaseManager()
{
    close();
}

QString DatabaseManager::defaultDatabasePath()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return directory.isEmpty() ? QString() : QDir(directory).filePath(QStringLiteral("data/lockerhub.sqlite"));
}

bool DatabaseManager::open(const QString &filePath, const QList<Cabinet> &inventory)
{
    close();
    lastError.clear();
    if (filePath.trimmed().isEmpty() || filePath == QStringLiteral(":memory:")) {
        return fail(tr("数据库文件路径无效"));
    }
    if (inventory.isEmpty()) {
        return fail(tr("柜机元数据不可用"));
    }
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        return fail(tr("无法加载 QSQLITE 驱动"));
    }

    const QFileInfo file(filePath);
    if (file.exists() && !file.isFile()) {
        return fail(tr("数据库路径指向的不是文件"), file.absoluteFilePath());
    }
    if (!QDir().mkpath(file.absolutePath())) {
        return fail(tr("无法创建数据库目录"), file.absolutePath());
    }

    const QString name = QStringLiteral("lockerhub-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    connection.setDatabaseName(file.absoluteFilePath());
    connection.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!connection.open()) {
        fail(tr("无法打开 SQLite 文件"), connection.lastError().text());
        close();
        return false;
    }
    if (!initialize(inventory)) {
        close();
        return false;
    }
    return true;
}

void DatabaseManager::close()
{
    if (connection.isValid()) {
        const QString name = connection.connectionName();
        connection.close();
        connection = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
}

bool DatabaseManager::fail(const QString &context, const QString &detail)
{
    lastError = detail.isEmpty() ? context : tr("%1（%2）").arg(context, detail);
    return false;
}

bool DatabaseManager::execute(const QString &statement, const QString &context)
{
    QSqlQuery query(connection);
    return query.exec(statement) || fail(context, query.lastError().text());
}

bool DatabaseManager::initialize(const QList<Cabinet> &inventory)
{
    if (!execute(QStringLiteral("PRAGMA foreign_keys = ON"), tr("无法启用 SQLite 外键"))) {
        return false;
    }
    QSqlQuery foreignKeys(connection);
    if (!foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys")) ||
        !foreignKeys.next() || foreignKeys.value(0).toInt() != 1) {
        return fail(tr("SQLite 外键未生效"), foreignKeys.lastError().text());
    }
    foreignKeys.finish();

    // 先取得写锁再读取版本，避免两个进程同时尝试建立同一个新库。
    if (!execute(QStringLiteral("BEGIN IMMEDIATE"), tr("数据库不可写或正在使用"))) {
        return false;
    }
    if (migrate() && validateSchema() && seedInventory(inventory) &&
        execute(QStringLiteral("COMMIT"), tr("无法提交数据库初始化"))) {
        return true;
    }

    const QString reason = lastError;
    if (!execute(QStringLiteral("ROLLBACK"), tr("无法回滚数据库初始化"))) {
        lastError = tr("%1。%2").arg(reason, lastError);
    } else {
        lastError = reason;
    }
    return false;
}

bool DatabaseManager::migrate()
{
    QSqlQuery versionQuery(connection);
    if (!versionQuery.exec(QStringLiteral("PRAGMA user_version")) || !versionQuery.next()) {
        return fail(tr("无法读取数据库版本"), versionQuery.lastError().text());
    }
    const int version = versionQuery.value(0).toInt();
    versionQuery.finish();
    switch (version) {
    case SchemaVersion:
        return true;
    case 0:
        break;
    default:
        return fail(tr("数据库版本 %1 不受支持，当前支持版本 %2").arg(version).arg(SchemaVersion));
    }

    QSqlQuery existing(connection);
    if (!existing.exec(QStringLiteral(
            "SELECT COUNT(*) FROM sqlite_schema WHERE name NOT GLOB 'sqlite_*'")) || !existing.next()) {
        return fail(tr("无法检查未初始化的数据库"), existing.lastError().text());
    }
    const bool empty = existing.value(0).toInt() == 0;
    existing.finish();
    if (!empty) {
        return fail(tr("现有数据库包含未标注版本的结构，无法初始化"));
    }

    QFile schema(QStringLiteral(":/lockerhub/database/schema_v1.sql"));
    if (!schema.open(QIODevice::ReadOnly)) {
        return fail(tr("无法读取数据库迁移资源"), schema.errorString());
    }
    // v1 资源仅含独立 DDL，每个分号结束一条语句，没有触发器或含分号的字符串。
    const auto statements = QString::fromUtf8(schema.readAll()).split(QLatin1Char(';'));
    for (const auto &statement : statements) {
        const QString sql = statement.trimmed();
        if (!sql.isEmpty() && !execute(sql, tr("创建数据库结构失败"))) {
            return false;
        }
    }
    return execute(QStringLiteral("PRAGMA user_version = %1").arg(SchemaVersion),
                   tr("无法写入数据库版本"));
}

bool DatabaseManager::validateSchema()
{
    struct RequiredTable {
        QString name;
        QString columns;
        QSet<QString> references;
    };
    const RequiredTable required[]{
        {"cabinets", "id, name, location, last_seen_at", {}},
        {"lockers", "id, cabinet_id, size, last_door, last_occupancy, last_health, updated_at",
            {"cabinet_id:cabinets:id"}},
        {"parcels", "id, locker_id, status, code_hash, code_salt, code_expires_at, deposited_at, picked_at, created_at",
            {"locker_id:lockers:id"}},
        {"operations", "id, parcel_id, locker_id, kind, status, session_id, deadline_at, created_at, updated_at, error",
            {"parcel_id:parcels:id", "locker_id:lockers:id"}},
        {"command_records", "request_id, operation_id, action, cabinet_id, locker_id, session_id, status, sent_at, ack_at, error",
            {"operation_id:operations:id", "cabinet_id:cabinets:id", "locker_id:lockers:id"}},
        {"alarms", "id, cabinet_id, locker_id, code, severity, status, first_at, last_at, confirmed_at, resolved_at, note",
            {"cabinet_id:cabinets:id", "locker_id:lockers:id"}},
        {"operation_logs", "id, operation_id, cabinet_id, locker_id, action, result, created_at, detail",
            {"operation_id:operations:id", "cabinet_id:cabinets:id", "locker_id:lockers:id"}}
    };
    for (const auto &[name, columns, expectedReferences] : required) {
        if (!execute(QStringLiteral("SELECT %1 FROM %2 LIMIT 0").arg(columns, name),
                     tr("数据库结构不完整：%1").arg(name))) {
            return false;
        }
        QSqlQuery references(connection);
        if (!references.exec(QStringLiteral("PRAGMA foreign_key_list(%1)").arg(name))) {
            return fail(tr("无法检查数据库外键"), references.lastError().text());
        }
        QSet<QString> found;
        while (references.next()) {
            found.insert(QStringLiteral("%1:%2:%3").arg(references.value(3).toString(),
                references.value(2).toString(), references.value(4).toString()));
        }
        if (references.lastError().isValid() || found != expectedReferences) {
            return fail(tr("数据库表的外键定义不正确"), name);
        }
    }

    const QPair<QString, QString> uniqueIndexes[]{
        {QStringLiteral("parcels"), QStringLiteral("one_active_parcel_per_locker")},
        {QStringLiteral("operations"), QStringLiteral("one_active_operation_per_locker")}
    };
    for (const auto &[table, name] : uniqueIndexes) {
        QSqlQuery indexes(connection);
        if (!indexes.exec(QStringLiteral("PRAGMA index_list(%1)").arg(table))) {
            return fail(tr("无法检查格口唯一索引"), indexes.lastError().text());
        }
        bool found = false;
        while (indexes.next()) {
            if (indexes.value(1).toString() == name && indexes.value(2).toBool() && indexes.value(4).toBool()) {
                found = true;
                break;
            }
        }
        if (!found) {
            return fail(tr("数据库缺少格口唯一索引"), name);
        }
        QSqlQuery columns(connection);
        if (!columns.exec(QStringLiteral("PRAGMA index_info(%1)").arg(name)) || !columns.next() ||
            columns.value(2).toString() != QStringLiteral("locker_id") || columns.next()) {
            return fail(tr("格口唯一索引的列不正确"), name);
        }
    }

    QSqlQuery integrity(connection);
    if (!integrity.exec(QStringLiteral("PRAGMA foreign_key_check"))) {
        return fail(tr("无法检查数据库外键完整性"), integrity.lastError().text());
    }
    if (integrity.next()) {
        return fail(tr("数据库已有记录违反外键约束"), integrity.value(0).toString());
    }
    if (integrity.lastError().isValid()) {
        return fail(tr("数据库外键检查失败"), integrity.lastError().text());
    }
    return true;
}

bool DatabaseManager::seedInventory(const QList<Cabinet> &inventory)
{
    QSqlQuery cabinetInsert(connection);
    if (!cabinetInsert.prepare(QStringLiteral(
            "INSERT INTO cabinets(id,name,location) VALUES (?,?,?) ON CONFLICT(id) DO NOTHING"))) {
        return fail(tr("无法准备柜机元数据写入"), cabinetInsert.lastError().text());
    }
    QSqlQuery lockerInsert(connection);
    if (!lockerInsert.prepare(QStringLiteral(
            "INSERT INTO lockers(id,cabinet_id,size) VALUES (?,?,?) ON CONFLICT(id) DO NOTHING"))) {
        return fail(tr("无法准备格口元数据写入"), lockerInsert.lastError().text());
    }

    // 既有柜机和格口的历史字段由后续业务管理，初始化只补缺失的种子记录。
    for (const auto &cabinet : inventory) {
        cabinetInsert.bindValue(0, cabinet.id);
        cabinetInsert.bindValue(1, QStringLiteral("LockerHub %1").arg(cabinet.id));
        cabinetInsert.bindValue(2, cabinet.location);
        if (!cabinetInsert.exec()) {
            return fail(tr("写入柜机 %1 失败").arg(cabinet.id), cabinetInsert.lastError().text());
        }
        for (const auto &locker : cabinet.lockers) {
            lockerInsert.bindValue(0, locker.id);
            lockerInsert.bindValue(1, cabinet.id);
            lockerInsert.bindValue(2, sizeCode(locker.size));
            if (!lockerInsert.exec()) {
                return fail(tr("写入格口 %1 失败").arg(locker.id), lockerInsert.lastError().text());
            }
        }
    }
    return true;
}
