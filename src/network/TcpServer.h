#pragma once

#include "FrameDecoder.h"

#include <QHash>
#include <QQueue>
#include <QTcpServer>

class QTcpSocket;

class TcpServer : public QObject
{
    Q_OBJECT

public:
    static constexpr quint16 DefaultPort = 9000;
    explicit TcpServer(QObject *parent = nullptr);
    ~TcpServer() override;

    bool start(quint16 port = DefaultPort);
    void stop();
    void disconnectDevice(const QString &deviceId, const QUuid &sessionId);
    QUuid deviceSession(const QString &deviceId) const;
    bool canControl(const QString &deviceId, const QUuid &sessionId) const;
    void enableControl(const QString &deviceId, const QUuid &sessionId);
    bool sendCommand(const QString &deviceId, const QUuid &sessionId, const QUuid &requestId,
                     const QJsonObject &payload);
    bool isListening() const { return listener.isListening(); }
    quint16 port() const { return listener.serverPort(); }
    int registeredCount() const { return registered.size(); }
    QString listenError() const { return listener.errorString(); }

signals:
    void listeningChanged();
    void deviceRegistered(const QString &deviceId, const QUuid &sessionId);
    void deviceDisconnected(const QString &deviceId, const QUuid &sessionId);
    void messageReceived(const LockerProtocol::Message &message);
    void frameObserved(bool outgoing, const LockerProtocol::Message &message, const QString &error);
    void frameRejected(const QString &device, const QUuid &session, const QString &error);

private:
    struct Session {
        LockerProtocol::FrameDecoder decoder;
        QString deviceId;
        QUuid sessionId;
        qint64 lastSequence = 0;
        qint64 nextOutgoing = 2;
        bool controlEnabled = false;
    };

    void acceptConnections();
    void readSocket(QTcpSocket *socket);
    void handleMessage(QTcpSocket *socket, const LockerProtocol::Message &message);
    void registerDevice(QTcpSocket *socket, const LockerProtocol::Message &message);
    void removeSocket(QTcpSocket *socket);

    QTcpServer listener;
    QHash<QTcpSocket *, Session> sessions;
    QHash<QString, QTcpSocket *> registered;
    QHash<QString, QQueue<QUuid>> recentSessions;
};
