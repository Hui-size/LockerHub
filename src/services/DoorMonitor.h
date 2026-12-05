#pragma once

#include "../database/LockerRepository.h"
#include "DoorTiming.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

class LockerService;
class TcpServer;

class DoorMonitor final : public QObject
{
    Q_OBJECT

public:
    DoorMonitor(TcpServer *server, LockerService *service, LockerRepository *repository,
                QObject *parent = nullptr,
                int monitorMs = DoorTiming::AutoCloseMs + DoorTiming::ReportGraceMs);
    QString notice() const;

signals:
    void changed();

private:
    void updateCabinet(int index);
    void raise(const QString &cabinetId, const QString &lockerId, const QString &reason);
    void resolve(const QString &lockerId);

    struct Watch {
        QString cabinetId;
        QDeadlineTimer deadline;
    };

    LockerService *service;
    LockerRepository *repository;
    const int monitorMs;
    QTimer timer;
    QHash<QString, Watch> watches;
    QHash<QString, AlarmRecord> alarms;
    QString storageError;
};
