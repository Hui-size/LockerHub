#pragma once

#include "../database/LockerRepository.h"
#include "Protocol.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

class CommandTracker;
class DeviceSync;
class TcpServer;

class OperationReviewService final : public QObject
{
    Q_OBJECT

public:
    OperationReviewService(TcpServer *server, DeviceSync *sync, CommandTracker *commands,
                           LockerRepository *repository, QObject *parent = nullptr);
    bool records(QList<UncertainOperation> &out, QString &error);
    bool requestSnapshot(const QString &cabinet, QString &error);
    bool evidence(const UncertainOperation &entry, ReviewDecision &decision, QString &description) const;
    bool apply(const UncertainOperation &entry, ReviewDecision decision, const QString &reason,
               DepositReceipt &receipt, QString &error);

signals:
    void changed();
    void settled(const QString &cabinet, const QString &locker, const QString &operation);

private:
    void requestOutstanding();
    void receiveSnapshot(const LockerProtocol::Message &message);
    ReviewDecision classify(const UncertainOperation &entry, const QJsonObject &row) const;

    struct Probe {
        QUuid session;
        QUuid request;
        QDateTime requestedAt;
        QDeadlineTimer deadline;
        QHash<QString, QJsonObject> lockers;
        bool received = false;
        bool expired = false;
    };

    TcpServer *server;
    LockerRepository *repository;
    QHash<QString, Probe> probes;
    QTimer timer;
};
