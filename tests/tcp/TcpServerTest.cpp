#include "TcpServer.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QTest>

using namespace LockerProtocol;

namespace {

QByteArray packet(Type type, const QString &device, const QUuid &session, qint64 seq)
{
    QJsonObject body;
    switch (type) {
    case Type::Register:
        body = {{"name", QStringLiteral("校园测试柜")}, {"locker_count", 12}};
        break;
    case Type::Heartbeat:
        body = {{"uptime_ms", 10}};
        break;
    case Type::RegisterAck:
        body = {{"ok", true}};
        break;
    default:
        return {};
    }
    Error error;
    return encode({type, device, session, seq, QDateTime::currentDateTimeUtc(), std::nullopt, body}, error);
}

bool openPeer(QTcpSocket &peer, const TcpServer &server)
{
    peer.connectToHost(QHostAddress::LocalHost, server.port());
    return QTest::qWaitFor([&] { return peer.state() == QAbstractSocket::ConnectedState; }, 2000);
}

DecodeResult reply(QTcpSocket &peer)
{
    if (!QTest::qWaitFor([&] { return peer.canReadLine(); }, 2000))
        return {};
    return decode(peer.readLine().chopped(1));
}

bool join(QTcpSocket &peer, const TcpServer &server, const QString &device, const QUuid &session)
{
    if (!openPeer(peer, server))
        return false;
    peer.write(packet(Type::Register, device, session, 1));
    const auto response = reply(peer);
    return response.message && response.message->type == Type::RegisterAck
        && response.message->sequence == 1 && response.message->deviceId == device
        && response.message->sessionId == session && response.message->payload.value("ok").toBool();
}

} // namespace

class TcpServerTest : public QObject
{
    Q_OBJECT

private slots:
    void registersThreeDevices();
    void independentFraming();
    void rejectsBadAndDuplicateRegistration();
    void rejectsOldSequenceAndWrongSession();
    void malformedFrameAndOverflow();
    void rejectsIdleRegistration();
    void portConflictAndStop();
};

void TcpServerTest::registersThreeDevices()
{
    TcpServer server;
    QVERIFY(server.start(0));
    QStringList registrations;
    connect(&server, &TcpServer::deviceRegistered, this,
            [&](const QString &device) { registrations.append(device); });

    QTcpSocket first, second, third;
    QVERIFY(join(first, server, "A01", QUuid::createUuid()));
    QVERIFY(join(second, server, "B01", QUuid::createUuid()));
    QVERIFY(join(third, server, "C01", QUuid::createUuid()));
    QCOMPARE(server.registeredCount(), 3);
    QCOMPARE(registrations, QStringList({"A01", "B01", "C01"}));
}

void TcpServerTest::independentFraming()
{
    TcpServer server;
    QVERIFY(server.start(0));
    QTcpSocket first, second;
    QVERIFY(openPeer(first, server));
    QVERIFY(openPeer(second, server));
    const auto sidA = QUuid::createUuid();
    const auto sidB = QUuid::createUuid();
    const auto a = packet(Type::Register, "A01", sidA, 1);
    const auto b = packet(Type::Register, "B01", sidB, 1);
    QVERIFY(!a.isEmpty() && !b.isEmpty());
    QList<Message> received;
    connect(&server, &TcpServer::messageReceived, this, [&](const Message &message) { received.append(message); });

    first.write(a.first(13));
    second.write(b.first(23));
    QTest::qWait(30);
    QCOMPARE(server.registeredCount(), 0);
    second.write(b.sliced(23) + packet(Type::Heartbeat, "B01", sidB, 2));
    const auto responseB = reply(second);
    QVERIFY(responseB.message.has_value());
    QCOMPARE(responseB.message->sessionId, sidB);
    QCOMPARE(responseB.message->payload.value("ok").toBool(), true);
    QCOMPARE(server.registeredCount(), 1);
    QVERIFY(!first.canReadLine());

    first.write(a.sliced(13) + packet(Type::Heartbeat, "A01", sidA, 2));
    const auto responseA = reply(first);
    QVERIFY(responseA.message.has_value());
    QCOMPARE(responseA.message->sessionId, sidA);
    QTRY_COMPARE(received.size(), 2);
    QCOMPARE(received.at(0).deviceId, QStringLiteral("B01"));
    QCOMPARE(received.at(1).deviceId, QStringLiteral("A01"));
    QCOMPARE(server.registeredCount(), 2);
}

void TcpServerTest::rejectsBadAndDuplicateRegistration()
{
    TcpServer server;
    QVERIFY(server.start(0));
    QTcpSocket registered, duplicate, unknown, wrongSequence, noRegister;
    const auto firstId = QUuid::createUuid();
    QVERIFY(join(registered, server, "A01", firstId));

    QVERIFY(openPeer(duplicate, server));
    duplicate.write(packet(Type::Register, "A01", QUuid::createUuid(), 1));
    const auto denied = reply(duplicate);
    QVERIFY(denied.message.has_value());
    QCOMPARE(denied.message->payload.value("ok").toBool(), false);
    QCOMPARE(denied.message->payload.value("error").toString(), QStringLiteral("DEVICE_BUSY"));
    QTRY_COMPARE(duplicate.state(), QAbstractSocket::UnconnectedState);

    QVERIFY(openPeer(unknown, server));
    auto invalid = QJsonDocument::fromJson(packet(Type::Register, "A01", firstId, 1)).object();
    invalid.insert("device_id", "X99");
    unknown.write(QJsonDocument(invalid).toJson(QJsonDocument::Compact) + '\n');
    QTRY_COMPARE(unknown.state(), QAbstractSocket::UnconnectedState);
    QVERIFY(!unknown.canReadLine());

    QVERIFY(openPeer(wrongSequence, server));
    wrongSequence.write(packet(Type::Register, "C01", QUuid::createUuid(), 2));
    const auto rejectedSequence = reply(wrongSequence);
    QVERIFY(rejectedSequence.message.has_value());
    QCOMPARE(rejectedSequence.message->payload.value("error").toString(), QStringLiteral("INVALID_SEQUENCE"));

    int messages = 0;
    connect(&server, &TcpServer::messageReceived, this, [&](const Message &) { ++messages; });
    QVERIFY(openPeer(noRegister, server));
    noRegister.write(packet(Type::Heartbeat, "B01", QUuid::createUuid(), 1));
    QTRY_COMPARE(noRegister.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(messages, 0);
    QCOMPARE(server.registeredCount(), 1);
    QCOMPARE(registered.state(), QAbstractSocket::ConnectedState);
}

void TcpServerTest::rejectsOldSequenceAndWrongSession()
{
    TcpServer server;
    QVERIFY(server.start(0));
    const auto oldSession = QUuid::createUuid();
    QTcpSocket oldPeer;
    QVERIFY(join(oldPeer, server, "A01", oldSession));
    oldPeer.disconnectFromHost();
    QTRY_COMPARE(server.registeredCount(), 0);

    QTcpSocket reuse;
    QVERIFY(openPeer(reuse, server));
    reuse.write(packet(Type::Register, "A01", oldSession, 1));
    const auto denial = reply(reuse);
    QVERIFY(denial.message.has_value());
    QCOMPARE(denial.message->payload.value("error").toString(), QStringLiteral("SESSION_REUSED"));

    const auto session = QUuid::createUuid();
    QTcpSocket peer;
    QVERIFY(join(peer, server, "A01", session));
    QList<qint64> accepted;
    connect(&server, &TcpServer::messageReceived, this, [&](const Message &message) {
        accepted.append(message.sequence);
    });
    peer.write(packet(Type::Heartbeat, "A01", oldSession, 99)
               + packet(Type::Heartbeat, "B01", session, 98)
               + packet(Type::RegisterAck, "A01", session, 97)
               + packet(Type::Heartbeat, "A01", session, 3)
               + packet(Type::Heartbeat, "A01", session, 3)
               + packet(Type::Heartbeat, "A01", session, 2)
               + packet(Type::Heartbeat, "A01", session, 4));
    QTRY_VERIFY(accepted.contains(4));
    QCOMPARE(accepted, QList<qint64>({3, 4}));
}

void TcpServerTest::malformedFrameAndOverflow()
{
    TcpServer server;
    QVERIFY(server.start(0));
    const auto session = QUuid::createUuid();
    QTcpSocket peer;
    QVERIFY(join(peer, server, "A01", session));
    int messages = 0;
    connect(&server, &TcpServer::messageReceived, this, [&](const Message &) { ++messages; });
    peer.write(QByteArray("{oops}\n") + packet(Type::Heartbeat, "A01", session, 2));
    QTRY_COMPARE(messages, 1);
    peer.write(QByteArray(MaxFrameBytes + 1, 'x'));
    QTRY_COMPARE(peer.state(), QAbstractSocket::UnconnectedState);
    QTRY_COMPARE(server.registeredCount(), 0);
}

void TcpServerTest::rejectsIdleRegistration()
{
    TcpServer server;
    QVERIFY(server.start(0));
    QTcpSocket idle;
    QVERIFY(openPeer(idle, server));
    QTRY_COMPARE_WITH_TIMEOUT(idle.state(), QAbstractSocket::UnconnectedState, 7000);
    QCOMPARE(server.registeredCount(), 0);
}

void TcpServerTest::portConflictAndStop()
{
    QTcpServer occupied;
    QVERIFY(occupied.listen(QHostAddress::LocalHost, 0));
    const auto binding = occupied.serverPort();
    TcpServer server;
    QVERIFY(!server.start(binding));
    QVERIFY(!server.isListening());
    QVERIFY(!server.listenError().isEmpty());
    occupied.close();
    QVERIFY(server.start(binding));
    QCOMPARE(server.port(), binding);
    QTcpSocket registered, pending;
    QVERIFY(join(registered, server, "C01", QUuid::createUuid()));
    QVERIFY(openPeer(pending, server));
    pending.write("{");

    int closed = 0;
    connect(&server, &TcpServer::deviceDisconnected, this, [&](const QString &device) {
        if (device == "C01")
            ++closed;
    });
    server.stop();
    QTRY_COMPARE(registered.state(), QAbstractSocket::UnconnectedState);
    QTRY_COMPARE(pending.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(server.registeredCount(), 0);
    QCOMPARE(closed, 1);
    QVERIFY(!server.isListening());
    QVERIFY(server.start(binding));
    server.stop();
    QVERIFY(occupied.listen(QHostAddress::LocalHost, binding));
}

QTEST_GUILESS_MAIN(TcpServerTest)
#include "TcpServerTest.moc"
