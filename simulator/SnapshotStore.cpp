#include "SnapshotStore.h"

#include "Protocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

namespace {
constexpr qsizetype MaxSnapshotBytes = 256 * 1024;

QString label(const char *text)
{
    return QCoreApplication::translate("SnapshotStore", text);
}

bool validLockers(const SimCabinet &cabinet, const QJsonArray &lockers)
{
    if (lockers.size() != cabinet.lockers.size())
        return false;
    for (qsizetype i = 0; i < lockers.size(); ++i) {
        const auto expected = cabinet.lockers.at(i).toObject();
        const auto row = lockers.at(i).toObject();
        if (row.value("locker_id") != expected.value("locker_id") || row.value("size") != expected.value("size"))
            return false;
        const auto purpose = row.value("active_purpose");
        if (!purpose.isUndefined() &&
            ((purpose.toString() != "deposit" && purpose.toString() != "pickup") ||
             QUuid(row.value("active_request_id").toString()).isNull()))
            return false;
    }

    // 复用正式报文校验，防止本地文件中的坏状态在连接后被发送。
    LockerProtocol::Error error;
    const LockerProtocol::Message snapshot{
        LockerProtocol::Type::Snapshot, cabinet.id, QUuid::createUuid(), 1,
        QDateTime::currentDateTimeUtc(), std::nullopt, {{"lockers", lockers}}
    };
    return !LockerProtocol::encode(snapshot, error).isEmpty();
}

QList<SimCabinet> campusDefaults()
{
    QFile resource(QStringLiteral(":/simulator/campus.json"));
    if (!resource.open(QIODevice::ReadOnly))
        return {};

    const auto campus = QJsonDocument::fromJson(resource.readAll()).object();
    const auto sizes = campus.value("lockerSizes").toArray();
    const auto cabinets = campus.value("cabinets").toArray();
    if (sizes.size() != 12 || cabinets.size() != 3)
        return {};

    QList<SimCabinet> result;
    QSet<QString> ids;
    for (const auto entry : cabinets) {
        const auto metadata = entry.toObject();
        SimCabinet cabinet{metadata.value("id").toString(), metadata.value("location").toString(), {}};
        if (cabinet.name.isEmpty() || ids.contains(cabinet.id) || metadata.value("lockerCount").toInt() != 12)
            return {};
        for (int i = 0; i < sizes.size(); ++i) {
            cabinet.lockers.append(QJsonObject{
                {"locker_id", QStringLiteral("%1-%2").arg(cabinet.id).arg(i + 1, 2, 10, QLatin1Char('0'))},
                {"size", sizes.at(i)}, {"door", "CLOSED"}, {"occupancy", "EMPTY"},
                {"health", "NORMAL"}, {"active_request_id", QJsonValue::Null}
            });
        }
        if (!validLockers(cabinet, cabinet.lockers))
            return {};
        ids.insert(cabinet.id);
        result.append(cabinet);
    }
    return result;
}

} // namespace

SnapshotStore::SnapshotStore(const QString &filePath)
    : path(QFileInfo(filePath).absoluteFilePath()), owner(path + QStringLiteral(".owner.lock")),
      defaults(campusDefaults()), current(defaults)
{
    if (defaults.isEmpty()) {
        startupError = label("无法读取校园柜机配置。");
        return;
    }

    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        startupError = label("无法创建快照目录。");
        return;
    }

    owner.setStaleLockTime(0);
    if (!owner.tryLock()) {
        startupError = label("快照文件正在使用或无法加锁。");
        return;
    }

    if (QFileInfo::exists(path)) {
        restore(startupError);
    } else {
        save(defaults, startupError);
    }
}

bool SnapshotStore::restore(QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    if (file.size() > MaxSnapshotBytes) {
        error = label("快照文件超过大小上限。");
        return false;
    }
    const auto root = QJsonDocument::fromJson(file.read(MaxSnapshotBytes + 1)).object();
    const auto rows = root.value("cabinets").toObject();
    if (root.value("version").toInteger(-1) != 1 || rows.size() != defaults.size()) {
        error = label("快照格式或版本无效。");
        return false;
    }

    auto loaded = defaults;
    for (auto &cabinet : loaded) {
        const auto lockers = rows.value(cabinet.id).toArray();
        if (!validLockers(cabinet, lockers)) {
            error = label("格口快照无效：%1").arg(cabinet.id);
            return false;
        }
        cabinet.lockers = lockers;
    }
    current = loaded;
    return true;
}

bool SnapshotStore::save(const QList<SimCabinet> &next, QString &error)
{
    error.clear();
    QJsonObject rows;
    for (const auto &cabinet : next)
        rows.insert(cabinet.id, cabinet.lockers);

    const auto data = QJsonDocument(QJsonObject{{"version", 1}, {"cabinets", rows}}).toJson();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    current = next;
    return true;
}

bool SnapshotStore::update(int cabinet, int locker, const QString &door, const QString &occupancy,
                           const QString &health, QString &error)
{
    if (!isReady() || cabinet < 0 || cabinet >= current.size() ||
        locker < 0 || locker >= current.at(cabinet).lockers.size()) {
        error = label("柜机或格口不可用。");
        return false;
    }

    auto row = current.at(cabinet).lockers.at(locker).toObject();
    const bool parcelOperation = row.contains("active_purpose");
    if (parcelOperation && (row.value("door").toString() != door || row.value("occupancy").toString() != occupancy)) {
        error = label("格口正在办理存取件，测试编辑仅可调整设备健康状态。");
        return false;
    }
    row.insert("door", door);
    row.insert("occupancy", occupancy);
    row.insert("health", health);
    if (!parcelOperation)
        row.insert("active_request_id", QJsonValue::Null);
    return writeLocker(cabinet, locker, row, error);
}

bool SnapshotStore::saveCommandDoor(int cabinet, int locker, const QString &door,
                                        const QString &requestId, const QString &purpose, QString &error)
{
    if (!isReady() || cabinet < 0 || cabinet >= current.size() ||
        locker < 0 || locker >= current.at(cabinet).lockers.size()) {
        error = label("柜机或格口不可用。");
        return false;
    }

    auto row = current.at(cabinet).lockers.at(locker).toObject();
    row.insert("door", door);
    row.insert("active_request_id", requestId);
    if (purpose == "clear_locker")
        row.insert("occupancy", QStringLiteral("EMPTY"));
    if (purpose == "deposit" || purpose == "pickup")
        row.insert("active_purpose", purpose);
    else
        row.remove("active_purpose");
    return writeLocker(cabinet, locker, row, error);
}

bool SnapshotStore::expireDoor(int cabinet, int locker, bool jammed, QString &error)
{
    if (!isReady() || cabinet < 0 || cabinet >= current.size() ||
        locker < 0 || locker >= current.at(cabinet).lockers.size()) {
        error = label("模拟快照或格口不可用。");
        return false;
    }

    auto row = current.at(cabinet).lockers.at(locker).toObject();
    if (row.value("door").toString() != "OPEN" || row.value("health").toString() != "NORMAL") {
        error = label("当前门状态不允许自动关门。");
        return false;
    }

    // 自动关门从不改变占用传感器，也不改写关联的业务 UUID。
    if (jammed) {
        row.insert("health", QStringLiteral("FAULT"));
    } else {
        row.insert("door", QStringLiteral("CLOSED"));
        row.remove("active_purpose");
    }
    return writeLocker(cabinet, locker, row, error);
}

bool SnapshotStore::canApplyParcelAction(int cabinet, int locker, ParcelAction action) const
{
    if (!isReady() || cabinet < 0 || cabinet >= current.size() ||
        locker < 0 || locker >= current.at(cabinet).lockers.size())
        return false;

    const auto row = current.at(cabinet).lockers.at(locker).toObject();
    const auto occupancy = row.value("occupancy").toString();
    const auto purpose = row.value("active_purpose").toString();
    if ((purpose != "deposit" && purpose != "pickup") ||
        QUuid(row.value("active_request_id").toString()).isNull() ||
        row.value("door").toString() != "OPEN" || row.value("health").toString() != "NORMAL")
        return false;

    switch (action) {
    case ParcelAction::Put: return purpose == "deposit" && occupancy == "EMPTY";
    case ParcelAction::Take: return purpose == "pickup" && occupancy == "OCCUPIED";
    case ParcelAction::Close: return occupancy == "EMPTY" || occupancy == "OCCUPIED";
    }
    return false;
}

bool SnapshotStore::applyParcelAction(int cabinet, int locker, ParcelAction action, QString &error)
{
    if (!canApplyParcelAction(cabinet, locker, action)) {
        error = label("只能操作已开启、健康的存取件格口。");
        return false;
    }

    auto row = current.at(cabinet).lockers.at(locker).toObject();
    if (action == ParcelAction::Put) {
        row.insert("occupancy", QStringLiteral("OCCUPIED"));
    } else if (action == ParcelAction::Take) {
        row.insert("occupancy", QStringLiteral("EMPTY"));
    } else {
        // 关门上报仍携带业务 UUID，主端据此核对当前操作。
        row.insert("door", QStringLiteral("CLOSED"));
        row.remove("active_purpose");
    }
    return writeLocker(cabinet, locker, row, error);
}

bool SnapshotStore::writeLocker(int cabinet, int locker, const QJsonObject &row, QString &error)
{
    auto next = current;
    auto &target = next[cabinet];
    target.lockers.replace(locker, row);
    if (!validLockers(current.at(cabinet), target.lockers)) {
        error = label("格口状态无效。");
        return false;
    }
    return save(next, error);
}

bool SnapshotStore::reset(QString &error)
{
    if (!canReset()) {
        error = label("快照当前无法重置。");
        return false;
    }
    if (!save(defaults, error))
        return false;
    startupError.clear();
    return true;
}
