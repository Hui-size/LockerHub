#pragma once

#include "Protocol.h"
#include "../database/LockerRepository.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QTimer>

class DeviceSync;
class LockerService;
class TcpServer;

class CommandTracker final : public QObject
{
    Q_OBJECT
public:
    CommandTracker(TcpServer *server, DeviceSync *sync, LockerService *service,
                   LockerRepository *repository, QObject *parent = nullptr,
                   int ackTimeoutMs = 3000, int stateTimeoutMs = 5000);
    bool canSend(const QString &cabinetId, const QString &lockerId, DoorState target) const;
    bool requestDoor(const QString &cabinetId, const QString &lockerId, DoorState target);
    bool requestParcelDoor(const QString &cabinetId, const QString &lockerId, const QUuid &requestId,
                           CommandPurpose purpose);
    QString status(const QString &lockerId, const QString &operationId = {}) const;
    int awaitingAck() const;
    void reviewCleared(const QString &lockerId, const QString &operationId);

signals:
    void changed();
    void depositCompleted(const QString &parcelId, const QString &lockerId, const QString &code);
    void anomalyRaised(const QString &cabinet, const QString &locker, const QString &code, const QString &reason);
    void reviewSynchronized(const QString &cabinet, const QString &locker);

private:
    struct Pending {
        LockerCommand command;
        DoorState target;
        OperationState phase = OperationState::Sent;
        QDeadlineTimer deadline;
        bool doorConfirmed = false;
        bool settling = false;
        bool ackReceived = false;
    };

    bool queueDoor(const LockerCommand &command, DoorState target);
    void confirmDoor(const QString &lockerId, CommandPurpose purpose);
    void receiveAck(const LockerProtocol::Message &message);
    void observeDoor(const LockerProtocol::Message &message);
    void observeParcelClose(const LockerCommand &command, const QJsonObject &state);
    void finish(const QString &lockerId, OperationState result, const QString &text, bool receivedAck = false,
                const QString &alarmCode = {});
    void refreshHolds();
    void sendPendingReviewClears();
    void publish(const LockerCommand &command, const QString &text);

    TcpServer *server;
    LockerService *service;
    LockerRepository *repository;
    const int ackTimeoutMs;
    const int stateTimeoutMs;
    QTimer timer;
    QTimer reviewRetry;
    QHash<QString, Pending> pending;
    QHash<QString, QPair<QString, QString>> statuses;
};
