#pragma once

#include "Protocol.h"
#include "../models/LockerDomain.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QStringList>
#include <QTimer>

class LockerService;
class TcpServer;

class DeviceSync final : public QObject
{
    Q_OBJECT

public:
    DeviceSync(TcpServer *server, LockerService *service, QObject *parent = nullptr);

signals:
    void reportApplied(int cabinetIndex, const QStringList &reportedEmptyLockers);
    void lockerReportApplied(const LockerProtocol::Message &message);
    void snapshotRejected(const QString &cabinetId);
    void snapshotApplied(const QString &cabinetId);
    void snapshotReportApplied(const LockerProtocol::Message &message);

private:
    struct Snapshot {
        QList<LockerUpdate> updates;
        QDateTime receivedAt;
    };

    struct Watch {
        QUuid session;
        QDeadlineTimer deadline;
        bool heartbeatSeen = false;
        bool synchronized = false;
        std::optional<Snapshot> pending;
    };

    void receive(const LockerProtocol::Message &message);
    bool applySnapshot(int index, QUuid session, const Snapshot &snapshot);
    void expire(const QString &deviceId);
    int cabinetIndex(const QString &id) const;

    TcpServer *server;
    LockerService *service;
    QTimer watchdog;
    QHash<QString, Watch> watches;
};
