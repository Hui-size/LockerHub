#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QUuid>

#include <optional>

namespace LockerProtocol {

inline constexpr int Version = 1;
inline constexpr qsizetype MaxFrameBytes = 64 * 1024;
inline constexpr qint64 MaxSequence = 9007199254740991LL;

enum class Type { Register, RegisterAck, Heartbeat, Snapshot, State, Command, Ack, Event };
enum class ErrorCode { None, InvalidUtf8, InvalidJson, InvalidField, FrameTooLong };

struct Message {
    Type type = Type::Register;
    QString deviceId;
    QUuid sessionId;
    qint64 sequence = 0;
    QDateTime timestamp;
    std::optional<QUuid> requestId;
    QJsonObject payload;
};

// detail 只包含固定的字段名或错误描述，可直接记录日志。
struct Error {
    ErrorCode code = ErrorCode::None;
    QString detail;
};

struct DecodeResult {
    std::optional<Message> message;
    Error error;
};

QString typeName(Type type);
// decode 的输入是单个 JSON 帧正文；encode 返回带 LF 的完整报文。
DecodeResult decode(QByteArrayView frame);
QByteArray encode(const Message &message, Error &error);

} // namespace LockerProtocol
