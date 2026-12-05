#include "Protocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStringConverter>
#include <QStringList>

#include <array>

namespace LockerProtocol {
namespace {

constexpr std::array types{
    Type::Register, Type::RegisterAck, Type::Heartbeat, Type::Snapshot,
    Type::State, Type::Command, Type::Ack, Type::Event
};

bool oneOf(const QJsonValue &value, const QStringList &choices)
{
    return value.isString() && choices.contains(value.toString());
}

bool nonBlank(const QJsonValue &value)
{
    return value.isString() && !value.toString().trimmed().isEmpty();
}

bool optional(const QJsonValue &value)
{
    return value.isUndefined() || value.isNull();
}

bool uuid(const QJsonValue &value)
{
    static const QRegularExpression format(
        QStringLiteral("\\A[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}\\z"));
    return value.isString() && format.match(value.toString()).hasMatch() && !QUuid(value.toString()).isNull();
}

bool lockerId(const QJsonValue &value, const QString &device)
{
    static const QRegularExpression suffix(QStringLiteral("\\A(?:0[1-9]|1[0-2])\\z"));
    const QString id = value.toString();
    return id.startsWith(device + '-') && suffix.match(id.sliced(device.size() + 1)).hasMatch();
}

QString stateError(const QJsonObject &state, const QString &device)
{
    if (!lockerId(state.value("locker_id"), device))
        return QStringLiteral("locker_id");
    if (!oneOf(state.value("door"), {"UNKNOWN", "CLOSED", "OPEN"}))
        return QStringLiteral("door");
    if (!oneOf(state.value("occupancy"), {"UNKNOWN", "EMPTY", "OCCUPIED"}))
        return QStringLiteral("occupancy");
    if (!oneOf(state.value("health"), {"UNKNOWN", "NORMAL", "FAULT"}))
        return QStringLiteral("health");
    const auto active = state.value("active_request_id");
    if (!optional(active) && !uuid(active))
        return QStringLiteral("active_request_id");
    return {};
}

QString snapshotError(const QJsonValue &lockers, const QString &device)
{
    const auto rows = lockers.toArray();
    if (rows.size() != 12)
        return QStringLiteral("lockers");
    QSet<QString> ids;
    for (const auto row : rows) {
        const auto entry = row.toObject();
        const auto id = entry.value("locker_id").toString();
        if (!row.isObject() || ids.contains(id))
            return QStringLiteral("lockers");
        const auto field = stateError(entry, device);
        if (!field.isEmpty())
            return QStringLiteral("lockers[].") + field;
        if (!oneOf(entry.value("size"), {"S", "M", "L"}))
            return QStringLiteral("lockers[].size");
        ids.insert(id);
    }
    return {};
}

QString commandError(Type type, const QJsonObject &data, const QString &device)
{
    const auto action = data.value("action");
    if (!oneOf(action, {"open_door", "close_door", "request_snapshot", "clear_locker"}))
        return QStringLiteral("action");
    const auto id = data.value("locker_id");
    if (!lockerId(id, device) && !(action.toString() == "request_snapshot" && optional(id)))
        return QStringLiteral("locker_id");

    if (type == Type::Ack) {
        if (!data.value("ok").isBool())
            return QStringLiteral("ok");
        const auto errorCode = data.value("error_code");
        if (!errorCode.isString() || (!data.value("ok").toBool() && !nonBlank(errorCode)))
            return QStringLiteral("error_code");
        return data.value("message").isString() ? QString() : QStringLiteral("message");
    }

    if (!oneOf(data.value("purpose"), {"deposit", "pickup", "maintenance"}))
        return QStringLiteral("purpose");
    if (action.toString() == "clear_locker" && data.value("purpose").toString() != "maintenance")
        return QStringLiteral("purpose");
    if (!data.value("params").isObject())
        return QStringLiteral("params");
    const auto operation = data.value("params").toObject().value("operation_request_id");
    return operation.isUndefined() || uuid(operation) ? QString() : QStringLiteral("params.operation_request_id");
}

QString payloadError(Type type, const QJsonObject &data, const QString &device)
{
    switch (type) {
    case Type::Register:
        if (!nonBlank(data.value("name")))
            return QStringLiteral("name");
        return data.value("locker_count").toInteger(-1) == 12 ? QString() : QStringLiteral("locker_count");
    case Type::RegisterAck: {
        const auto ok = data.value("ok");
        if (!ok.isBool())
            return QStringLiteral("ok");
        const auto error = data.value("error");
        if (ok.toBool() ? (!optional(error) && !error.isString()) : !nonBlank(error))
            return QStringLiteral("error");
        return {};
    }
    case Type::Heartbeat: {
        const auto uptime = data.value("uptime_ms").toInteger(-1);
        return uptime >= 0 && uptime <= MaxSequence ? QString() : QStringLiteral("uptime_ms");
    }
    case Type::Snapshot:
        return snapshotError(data.value("lockers"), device);
    case Type::State:
        return stateError(data, device);
    case Type::Command:
    case Type::Ack:
        return commandError(type, data, device);
    case Type::Event: {
        if (!uuid(data.value("event_id")))
            return QStringLiteral("event_id");
        const auto id = data.value("locker_id");
        if (!optional(id) && !lockerId(id, device))
            return QStringLiteral("locker_id");
        for (const auto &field : {QStringLiteral("code"), QStringLiteral("severity"), QStringLiteral("message")}) {
            if (!nonBlank(data.value(field)))
                return field;
        }
        const auto related = data.value("related_request_id");
        return optional(related) || uuid(related) ? QString() : QStringLiteral("related_request_id");
    }
    }
    return QStringLiteral("type");
}

DecodeResult invalidField(const QString &field)
{
    return {std::nullopt, {ErrorCode::InvalidField, QStringLiteral("invalid field: ") + field}};
}

DecodeResult readObject(const QJsonObject &object)
{
    if (object.value("version").toInteger(-1) != Version)
        return invalidField(QStringLiteral("version"));

    Message result;
    const auto name = object.value("type").toString();
    bool knownType = false;
    for (const auto candidate : types) {
        if (typeName(candidate) == name) {
            result.type = candidate;
            knownType = true;
            break;
        }
    }
    if (!knownType)
        return invalidField(QStringLiteral("type"));
    if (!oneOf(object.value("device_id"), {"A01", "B01", "C01"}))
        return invalidField(QStringLiteral("device_id"));
    result.deviceId = object.value("device_id").toString();
    if (!uuid(object.value("session_id")))
        return invalidField(QStringLiteral("session_id"));
    result.sessionId = QUuid(object.value("session_id").toString());

    result.sequence = object.value("seq").toInteger(0);
    if (result.sequence <= 0 || result.sequence > MaxSequence)
        return invalidField(QStringLiteral("seq"));

    static const QRegularExpression utcMillis(
        QStringLiteral("\\A[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\\.[0-9]{3}(?:Z|\\+00:00)\\z"));
    const auto stamp = object.value("timestamp").toString();
    if (!utcMillis.match(stamp).hasMatch())
        return invalidField(QStringLiteral("timestamp"));
    result.timestamp = QDateTime::fromString(stamp, Qt::ISODateWithMs).toUTC();
    if (!result.timestamp.isValid())
        return invalidField(QStringLiteral("timestamp"));

    const auto request = object.value("request_id");
    const bool needsRequest = result.type == Type::Command || result.type == Type::Ack;
    if (needsRequest || !request.isUndefined()) {
        if (!uuid(request))
            return invalidField(QStringLiteral("request_id"));
        result.requestId = QUuid(request.toString());
    }
    const auto payload = object.value("payload");
    if (!payload.isObject())
        return invalidField(QStringLiteral("payload"));
    result.payload = payload.toObject();
    const auto field = payloadError(result.type, result.payload, result.deviceId);
    if (!field.isEmpty())
        return invalidField(QStringLiteral("payload.") + field);
    return {result, {}};
}

} // namespace

QString typeName(Type type)
{
    switch (type) {
    case Type::Register: return QStringLiteral("register");
    case Type::RegisterAck: return QStringLiteral("register_ack");
    case Type::Heartbeat: return QStringLiteral("heartbeat");
    case Type::Snapshot: return QStringLiteral("snapshot");
    case Type::State: return QStringLiteral("state");
    case Type::Command: return QStringLiteral("command");
    case Type::Ack: return QStringLiteral("ack");
    case Type::Event: return QStringLiteral("event");
    }
    return {};
}

DecodeResult decode(QByteArrayView frame)
{
    if (frame.size() > MaxFrameBytes)
        return {std::nullopt, {ErrorCode::FrameTooLong, QStringLiteral("frame exceeds 64 KiB")}};
    // 只在完整帧上检查 UTF-8，因此字符可横跨多个 readyRead。
    QStringDecoder utf8(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString checked = utf8(frame);
    if (utf8.hasError())
        return {std::nullopt, {ErrorCode::InvalidUtf8, QStringLiteral("invalid UTF-8")}};
    const auto document = QJsonDocument::fromJson(QByteArray::fromRawData(frame.data(), frame.size()));
    if (!document.isObject())
        return {std::nullopt, {ErrorCode::InvalidJson, QStringLiteral("invalid JSON object")}};
    return readObject(document.object());
}

QByteArray encode(const Message &message, Error &error)
{
    QJsonObject envelope{
        {"version", Version}, {"type", typeName(message.type)}, {"device_id", message.deviceId},
        {"session_id", message.sessionId.toString(QUuid::WithoutBraces)}, {"seq", message.sequence},
        {"timestamp", message.timestamp.toUTC().toString(Qt::ISODateWithMs)}, {"payload", message.payload}
    };
    if (message.requestId)
        envelope.insert("request_id", message.requestId->toString(QUuid::WithoutBraces));
    error = readObject(envelope).error;
    if (error.code != ErrorCode::None)
        return {};
    auto body = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
    if (body.size() > MaxFrameBytes) {
        error = {ErrorCode::FrameTooLong, QStringLiteral("frame exceeds 64 KiB")};
        return {};
    }
    body.append('\n');
    return body;
}

} // namespace LockerProtocol
