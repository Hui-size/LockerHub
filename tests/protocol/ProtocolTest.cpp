#include "FrameDecoder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

using namespace LockerProtocol;

namespace {

const QUuid session(QStringLiteral("3e3cee3c-be67-410e-b75d-7940c9d510cb"));
const QUuid request(QStringLiteral("96d44a17-deae-421c-a105-5dc7605a5331"));
const QString requestText = request.toString(QUuid::WithoutBraces);

QJsonObject state(const QString &id = QStringLiteral("A01-01"))
{
    return {{"locker_id", id}, {"door", "CLOSED"}, {"occupancy", "EMPTY"}, {"health", "NORMAL"},
            {"active_request_id", QJsonValue::Null}};
}

QJsonArray snapshot()
{
    QJsonArray lockers;
    for (int index = 1; index <= 12; ++index) {
        auto row = state(QStringLiteral("A01-%1").arg(index, 2, 10, QChar('0')));
        row.insert("size", "S");
        lockers.append(row);
    }
    return lockers;
}

Message message(Type type = Type::Register, QJsonObject payload = {{"name", QStringLiteral("宿舍东区")},
                                                                  {"locker_count", 12}})
{
    const auto timestamp = QDateTime::fromString(QStringLiteral("2026-12-04T08:30:00.123Z"), Qt::ISODateWithMs);
    std::optional<QUuid> correlation;
    if (type == Type::Command || type == Type::Ack)
        correlation = request;
    return {type, QStringLiteral("A01"), session, 1, timestamp, correlation, payload};
}

QByteArray registration()
{
    Error error;
    return encode(message(), error);
}

QJsonObject registrationObject()
{
    return QJsonDocument::fromJson(registration()).object();
}

DecodeResult read(const QJsonObject &json)
{
    return decode(QJsonDocument(json).toJson(QJsonDocument::Compact));
}

} // namespace

class ProtocolTest : public QObject {
    Q_OBJECT

private slots:
    void messageTypes();
    void fragmentedFrames();
    void chineseSplitAcrossBytes();
    void gluedFramesAndCrlf();
    void malformedThenValid();
    void missingAndInvalidFields();
    void validatesWholeSnapshot();
    void acceptsLimitAndDisconnectsOnOverflow();
    void limitsErrorsAndOutgoingFrames();
};

void ProtocolTest::messageTypes()
{
    const QJsonObject command{{"action", "open_door"}, {"locker_id", "A01-01"},
                              {"purpose", "deposit"}, {"params", QJsonObject{}}};
    const QJsonObject ack{{"action", "open_door"}, {"locker_id", "A01-01"}, {"ok", true},
                          {"message", "accepted"}, {"error_code", ""}};
    const QJsonObject event{{"event_id", session.toString(QUuid::WithoutBraces)}, {"locker_id", QJsonValue::Null},
                            {"code", "door_close_timeout"}, {"severity", "WARN"},
                            {"message", QStringLiteral("柜门超时")}, {"related_request_id", requestText}};
    const QList<Message> cases{
        message(), message(Type::RegisterAck, {{"ok", true}}),
        message(Type::RegisterAck, {{"ok", false}, {"error", "BUSY"}}),
        message(Type::Heartbeat, {{"uptime_ms", 0}}),
        message(Type::Snapshot, {{"lockers", snapshot()}}),
        message(Type::State, state()), message(Type::Command, command), message(Type::Ack, ack),
        message(Type::Event, event),
        message(Type::Command, {{"action", "request_snapshot"}, {"locker_id", QJsonValue::Null},
                                {"purpose", "maintenance"}, {"params", QJsonObject{}}})
    };
    for (const auto &item : cases) {
        Error error;
        const auto wire = encode(item, error);
        QVERIFY2(!wire.isEmpty(), qPrintable(error.detail));
        QCOMPARE(error.code, ErrorCode::None);
        QVERIFY(wire.endsWith('\n'));
        const auto result = decode(QByteArrayView(wire).chopped(1));
        QVERIFY2(result.message.has_value(), qPrintable(result.error.detail));
        QCOMPARE(result.message->type, item.type);
        QCOMPARE(result.message->deviceId, item.deviceId);
        QCOMPARE(result.message->sessionId, item.sessionId);
        QCOMPARE(result.message->sequence, item.sequence);
        QCOMPARE(result.message->timestamp, item.timestamp);
        QCOMPARE(result.message->requestId, item.requestId);
        QCOMPARE(result.message->payload, item.payload);
    }
}

void ProtocolTest::fragmentedFrames()
{
    const QByteArray frame = registration();
    QVERIFY(!frame.isEmpty());
    FrameDecoder active;
    FrameDecoder other;
    QVERIFY(active.feed(frame.first(17)).isEmpty());
    QVERIFY(active.feed(frame.sliced(17, frame.size() - 18)).isEmpty());
    QCOMPARE(other.feed(frame).size(), 1);
    const auto frames = active.feed("\n");
    QCOMPARE(frames.size(), 1);
    QVERIFY(frames.first().message.has_value());
    QVERIFY(!active.mustDisconnect());
}

void ProtocolTest::chineseSplitAcrossBytes()
{
    const auto frame = registration();
    const auto chinese = frame.indexOf(QStringLiteral("宿").toUtf8());
    QVERIFY(chinese >= 0);
    FrameDecoder decoder;
    QVERIFY(decoder.feed(frame.first(chinese + 1)).isEmpty());
    QVERIFY(decoder.feed(frame.sliced(chinese + 1, 1)).isEmpty());
    const auto frames = decoder.feed(frame.sliced(chinese + 2));
    QCOMPARE(frames.size(), 1);
    QVERIFY(frames.first().message.has_value());
    QCOMPARE(frames.first().message->payload.value("name").toString(), QStringLiteral("宿舍东区"));
}

void ProtocolTest::gluedFramesAndCrlf()
{
    auto second = registrationObject();
    second.insert("seq", 2);
    const QByteArray secondBody = QJsonDocument(second).toJson(QJsonDocument::Compact);
    FrameDecoder decoder;
    const auto results = decoder.feed(registration() + secondBody + "\r\n" + registration());
    QCOMPARE(results.size(), 3);
    const QList<qint64> expected{1, 2, 1};
    for (qsizetype index = 0; index < results.size(); ++index) {
        QVERIFY(results[index].message.has_value());
        QCOMPARE(results[index].message->sequence, expected[index]);
    }
}

void ProtocolTest::malformedThenValid()
{
    FrameDecoder decoder;
    const QByteArray badUtf8("{\"text\":\"\xc3\"}\n");
    const auto events = decoder.feed(QByteArray("{oops}\n[]\n") + badUtf8 + registration());
    QCOMPARE(events.size(), 4);
    for (int index = 0; index < 3; ++index)
        QVERIFY(!events[index].message.has_value());
    QCOMPARE(events[0].error.code, ErrorCode::InvalidJson);
    QCOMPARE(events[1].error.code, ErrorCode::InvalidJson);
    QCOMPARE(events[2].error.code, ErrorCode::InvalidUtf8);
    QVERIFY(events[3].message.has_value());
    QVERIFY(!decoder.mustDisconnect());
}

void ProtocolTest::missingAndInvalidFields()
{
    const auto original = registrationObject();
    for (const auto &field : original.keys()) {
        auto incomplete = original;
        incomplete.remove(field);
        const auto result = read(incomplete);
        QVERIFY2(!result.message, qPrintable(field));
        QCOMPARE(result.error.code, ErrorCode::InvalidField);
    }
    const QList<QPair<QString, QJsonValue>> invalid{
        {"version", 2}, {"type", "bad-type"}, {"device_id", "X99"}, {"session_id", "bad"},
        {"seq", "1"}, {"seq", 0}, {"seq", 1.5}, {"seq", MaxSequence + 1},
        {"timestamp", "2026-12-04T08:30:00Z"}, {"timestamp", "2026-12-04T08:30:00.123+08:00"},
        {"timestamp", "2026-02-30T08:30:00.123Z"}, {"payload", QJsonArray{}}
    };
    for (const auto &[field, value] : invalid) {
        auto altered = original;
        altered.insert(field, value);
        const auto result = read(altered);
        QVERIFY2(!result.message.has_value(), qPrintable(field));
        QCOMPARE(result.error.code, ErrorCode::InvalidField);
    }
    auto command = original;
    command.insert("type", "command");
    command.insert("payload", QJsonObject{{"action", "open_door"}, {"locker_id", "A01-01"},
                                           {"purpose", "deposit"}, {"params", QJsonObject{}}});
    QCOMPARE(read(command).error.detail, QStringLiteral("invalid field: request_id"));
    command.insert("request_id", requestText);
    QVERIFY(read(command).message.has_value());
    auto payload = command.value("payload").toObject();
    payload.insert("locker_id", "B01-01");
    command.insert("payload", payload);
    QVERIFY(!read(command).message.has_value());
    auto heartbeat = message(Type::Heartbeat, {{"uptime_ms", -1}});
    Error error;
    QVERIFY(encode(heartbeat, error).isEmpty());
    QCOMPARE(error.detail, QStringLiteral("invalid field: payload.uptime_ms"));
}

void ProtocolTest::validatesWholeSnapshot()
{
    auto lockers = snapshot();
    auto envelope = registrationObject();
    envelope.insert("type", "snapshot");
    auto last = lockers.at(11).toObject();
    last.insert("door", "JAMMED");
    lockers.replace(11, last);
    envelope.insert("payload", QJsonObject{{"lockers", lockers}});
    const auto invalid = read(envelope);
    QVERIFY(!invalid.message.has_value());
    QCOMPARE(invalid.error.detail, QStringLiteral("invalid field: payload.lockers[].door"));
    lockers.replace(11, lockers.at(0));
    envelope.insert("payload", QJsonObject{{"lockers", lockers}});
    QVERIFY(!read(envelope).message.has_value());
    lockers.removeLast();
    envelope.insert("payload", QJsonObject{{"lockers", lockers}});
    QVERIFY(!read(envelope).message.has_value());
}

void ProtocolTest::acceptsLimitAndDisconnectsOnOverflow()
{
    auto body = registration().chopped(1);
    body.append(QByteArray(MaxFrameBytes - body.size(), ' '));
    FrameDecoder exact;
    const auto atLimit = exact.feed(body + "\n");
    QCOMPARE(atLimit.size(), 1);
    QVERIFY(atLimit.first().message.has_value());
    QVERIFY(!exact.mustDisconnect());
    QVERIFY(exact.feed(body + "\r").isEmpty());
    const auto split = exact.feed("\n");
    QCOMPARE(split.size(), 1);
    QVERIFY(split.first().message.has_value());

    FrameDecoder excess;
    QVERIFY(excess.feed(body).isEmpty());
    const auto over = excess.feed("x");
    QCOMPARE(over.size(), 1);
    QCOMPARE(over.first().error.code, ErrorCode::FrameTooLong);
    QVERIFY(!over.first().message.has_value());
    QVERIFY(excess.mustDisconnect());
    QVERIFY(excess.feed(registration()).isEmpty());

    FrameDecoder sameChunk;
    const auto mixed = sameChunk.feed(registration() + body + "x\n" + registration());
    QCOMPARE(mixed.size(), 2);
    QVERIFY(mixed.first().message.has_value());
    QCOMPARE(mixed.last().error.code, ErrorCode::FrameTooLong);
}

void ProtocolTest::limitsErrorsAndOutgoingFrames()
{
    auto input = registrationObject();
    const QString unknown(4000, QChar('x'));
    input.insert("type", unknown);
    const auto bad = read(input);
    QCOMPARE(bad.error.detail, QStringLiteral("invalid field: type"));
    QVERIFY(!bad.error.detail.contains(unknown));

    auto longMessage = message();
    longMessage.payload.insert("name", QString(MaxFrameBytes, QChar('a')));
    Error error;
    QVERIFY(encode(longMessage, error).isEmpty());
    QCOMPARE(error.code, ErrorCode::FrameTooLong);
}

QTEST_GUILESS_MAIN(ProtocolTest)
#include "ProtocolTest.moc"
