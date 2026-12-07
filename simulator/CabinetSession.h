#pragma once

#include "DoorTiming.h"
#include "FrameDecoder.h"

#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <functional>
#include <QJsonArray>
#include <QTcpSocket>
#include <QTimer>

class CabinetSession : public QObject
{
    Q_OBJECT

public:
    enum class AckFault { None, Delay, Drop };

    explicit CabinetSession(QString id, QString name, QObject *parent = nullptr);
    ~CabinetSession() override;
    QString status() const { return statusText; }
    bool isRequested() const { return requested; }
    bool isRegistered() const { return registered; }
    bool isHeartbeatPaused() const { return heartbeatPaused; }
    void setHeartbeatPaused(bool paused);
    bool publishLocker(int index, bool duplicate = false);
    void publishHealthRecovery(int index);
    void setTestMode(bool enabled);
    void setAckFault(AckFault fault);
    AckFault nextAckFault() const { return ackFault; }
    bool canInject() const;
    bool sendMalformedTestFrame();
    void simulateDisconnect();
    void setLockers(const QJsonArray &value);
    void setShortDoorTimeout(bool enabled);
    void setDoorJammed(int index, bool jammed);
    bool isDoorJammed(int index) const { return jammedDoors.contains(index); }
    void resetDoorTests();
    void setExpiryWriter(std::function<bool(int, bool, QString &)> writer);
    void setDoorWriter(std::function<bool(int, const QString &, const QString &, const QString &, QString &)> writer);
    void start(const QString &host, quint16 port);
    void stop();

signals:
    void statusChanged();
    void lockerChanged(int index);
    void activity(const QString &text);

private:
    void beginConnection();
    void scheduleRetry();
    void receive();
    void handleRegistration(const LockerProtocol::Message &message);
    void sendHeartbeat();
    void updateDoorTimer(int index);
    void expireDoor(int index);
    QJsonObject snapshotPayload() const;
    void handleCommand(const LockerProtocol::Message &message);
    bool sendCommandAck(const QString &action, const QJsonObject &payload, const QUuid &request);
    void clearAckFaults();
    QString executeDoorCommand(const QJsonObject &payload, const QUuid &request);
    bool send(LockerProtocol::Type type, const QJsonObject &payload, std::optional<QUuid> request = {},
              bool duplicate = false);
    void report(const QString &text);

    struct Reply {
        QByteArray commandHash;
        QJsonObject payload;
    };

    std::function<bool(int, const QString &, const QString &, const QString &, QString &)> writeDoor;
    QHash<QUuid, Reply> replies;
    std::function<bool(int, bool, QString &)> writeExpiry;
    QHash<int, QTimer *> doorTimers;
    QSet<int> jammedDoors;
    int doorTimeoutMs = DoorTiming::AutoCloseMs;
    qint64 lastIncoming = 0;
    const QString id;
    const QString name;
    QJsonArray lockers;
    QTcpSocket socket;
    LockerProtocol::FrameDecoder decoder;
    QTimer retry;
    QTimer attemptTimeout;
    QTimer heartbeat;
    QTimer delayedAck;
    QUuid delayedRequest;
    QJsonObject delayedPayload;
    AckFault ackFault = AckFault::None;
    QElapsedTimer uptime;
    QString statusText;
    QString host;
    quint16 port = 0;
    QUuid sessionId;
    qint64 nextSequence = 1;
    int retrySeconds = 1;
    bool requested = false;
    bool registered = false;
    bool heartbeatPaused = false;
    bool testMode = false;
};
