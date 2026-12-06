#include "TrafficLogModel.h"

#include "../network/TcpServer.h"

#include <QJsonArray>
#include <QJsonDocument>

using namespace LockerProtocol;

namespace {
QJsonObject fields(const QJsonObject &source, const QStringList &names)
{
    QJsonObject projection;
    for (const auto &name : names) {
        const auto value = source.value(name);
        if (!value.isUndefined())
            projection.insert(name, value);
    }
    return projection;
}

QString knownCode(const QJsonValue &value, const QStringList &known)
{
    const auto code = value.toString();
    return code.isEmpty() || known.contains(code) ? code : QStringLiteral("[已省略自由文本]");
}

QJsonObject safePayload(const Message &message)
{
    const auto &source = message.payload;
    switch (message.type) {
    case Type::Register:
        return fields(source, {"locker_count"});
    case Type::Heartbeat:
        return fields(source, {"uptime_ms"});
    case Type::State:
        return fields(source, {"locker_id", "door", "occupancy", "health", "active_request_id"});
    case Type::Snapshot: {
        QJsonArray rows;
        for (const auto &entry : source.value("lockers").toArray()) {
            rows.append(fields(entry.toObject(), {"locker_id", "size", "door", "occupancy", "health", "active_request_id"}));
        }
        return {{"lockers", rows}};
    }
    case Type::Command: {
        auto payload = fields(source, {"locker_id", "action", "purpose"});
        payload.insert("params", fields(source.value("params").toObject(), {"operation_request_id"}));
        return payload;
    }
    case Type::Ack: {
        auto payload = fields(source, {"locker_id", "action", "ok"});
        payload.insert("error_code", knownCode(source.value("error_code"),
            {"SAVE_FAILED", "FAULT", "BUSY", "INVALID_STATE", "REQUEST_CONFLICT", "UNKNOWN_LOCKER", "INVALID_PURPOSE"}));
        return payload;
    }
    case Type::RegisterAck: {
        auto payload = fields(source, {"ok"});
        if (!source.value("error").isUndefined()) {
            payload.insert("error", knownCode(source.value("error"), {"INVALID_SEQUENCE", "DEVICE_BUSY", "SESSION_REUSED"}));
        }
        return payload;
    }
    case Type::Event: {
        auto payload = fields(source, {"locker_id", "event_id", "related_request_id"});
        payload.insert("code", knownCode(source.value("code"), {"door_auto_closed", "door_close_timeout",
                                                                "door_fault_cleared"}));
        payload.insert("severity", knownCode(source.value("severity"), {"INFO", "WARN", "ERROR"}));
        return payload;
    }
    }
    return {};
}

QString textJson(QJsonObject object)
{
    constexpr qsizetype MaxDetailBytes = 8192;
    auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (bytes.size() > MaxDetailBytes) {
        object.insert("payload", QJsonObject{{"notice", QStringLiteral("详情超过 8 KiB，已省略报文内容")}});
        bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    }
    return QString::fromUtf8(bytes);
}
}

TrafficLogModel::TrafficLogModel(TcpServer *server, QObject *parent)
    : QAbstractTableModel(parent)
{
    connect(server, &TcpServer::frameObserved, this,
        [this](bool outgoing, const Message &message, const QString &error) {
        const auto type = typeName(message.type);
        const auto now = QDateTime::currentDateTime();
        // 编码失败的本地对象可能尚未经过协议校验，只记录失败原因。
        const auto payload = outgoing && !error.isEmpty() && message.type == Type::Command
            ? QJsonObject{} : safePayload(message);
        QString correlation;
        if (message.requestId)
            correlation = message.requestId->toString(QUuid::WithoutBraces);
        else if (message.type == Type::State)
            correlation = payload.value("active_request_id").toString();
        else if (message.type == Type::Event)
            correlation = payload.value("related_request_id").toString();

        QJsonObject document{{"direction", outgoing ? "send" : "receive"},
            {"observed_at", now.toString(Qt::ISODateWithMs)}, {"version", Version}, {"type", type},
            {"device_id", message.deviceId}, {"session_id", message.sessionId.toString(QUuid::WithoutBraces)},
            {"seq", message.sequence}, {"timestamp", message.timestamp.toString(Qt::ISODateWithMs)},
            {"payload", payload}};
        if (message.requestId)
            document.insert("request_id", correlation);
        if (!error.isEmpty())
            document.insert("log_error", error.left(160));
        const bool refused = payload.value("ok").isBool() && !payload.value("ok").toBool();
        const auto result = !error.isEmpty() ? error.left(160) : refused ? tr("设备拒绝") : QStringLiteral("—");
        append({now, outgoing, type, message.deviceId, correlation, result, textJson(document), message.sequence});
    });
    connect(server, &TcpServer::frameRejected, this, [this](const QString &device, const QUuid &session, const QString &error) {
        const auto now = QDateTime::currentDateTime();
        const auto reason = error.left(160);
        QJsonObject document{{"direction", "receive"}, {"observed_at", now.toString(Qt::ISODateWithMs)},
                             {"type", "invalid_frame"}, {"log_error", reason}};
        if (!device.isEmpty()) {
            document.insert("device_id", device);
            document.insert("session_id", session.toString(QUuid::WithoutBraces));
        }
        append({now, false, QStringLiteral("invalid_frame"), device, {}, reason, textJson(document), 0});
    });
}

void TrafficLogModel::append(Entry entry)
{
    if (entries.size() == Capacity) {
        beginRemoveRows({}, 0, 0);
        entries.pop_front();
        endRemoveRows();
    }
    const int row = rowCount();
    beginInsertRows({}, row, row);
    entries.push_back(std::move(entry));
    endInsertRows();
}

int TrafficLogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(entries.size());
}

int TrafficLogModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 7;
}

QVariant TrafficLogModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    const QStringList labels{tr("时间"), tr("方向"), tr("柜机"), tr("类型"), tr("seq"), tr("关联请求"), tr("结果／错误")};
    return labels.value(section);
}

QVariant TrafficLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const auto &entry = entries.at(index.row());
    switch (role) {
    case DirectionRole: return entry.outgoing ? QStringLiteral("send") : QStringLiteral("receive");
    case TypeRole: return entry.type;
    case DeviceRole: return entry.cabinet;
    case CorrelationRole: return entry.correlation;
    case DetailRole: return entry.detail;
    case Qt::DisplayRole:
        switch (index.column()) {
        case 0: return entry.observed.toString(QStringLiteral("HH:mm:ss.zzz"));
        case 1: return entry.outgoing ? tr("发送") : tr("接收");
        case 2: return entry.cabinet;
        case 3: return entry.type;
        case 4: return entry.sequence ? QString::number(entry.sequence) : QString{};
        case 5: return entry.correlation;
        case 6: return entry.result;
        default: break;
        }
        break;
    default: break;
    }
    return {};
}
