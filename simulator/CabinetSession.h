#pragma once

#include "FrameDecoder.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QTcpSocket>
#include <QTimer>

class CabinetSession : public QObject
{
    Q_OBJECT

public:
    explicit CabinetSession(QString id, QString name, QObject *parent = nullptr);
    ~CabinetSession() override;
    QString status() const { return statusText; }
    bool isRequested() const { return requested; }
    bool isHeartbeatPaused() const { return heartbeatPaused; }
    void setHeartbeatPaused(bool paused);
    bool publishLocker(int index);
    void setLockers(const QJsonArray &value) { lockers = value; }
    void start(const QString &host, quint16 port);
    void stop();

signals:
    void statusChanged();
    void activity(const QString &text);

private:
    void beginConnection();
    void scheduleRetry();
    void receive();
    void handleRegistration(const LockerProtocol::Message &message);
    void sendHeartbeat();
    bool send(LockerProtocol::Type type, const QJsonObject &payload);
    void report(const QString &text);

    const QString id;
    const QString name;
    QJsonArray lockers;
    QTcpSocket socket;
    LockerProtocol::FrameDecoder decoder;
    QTimer retry;
    QTimer attemptTimeout;
    QTimer heartbeat;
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
};
