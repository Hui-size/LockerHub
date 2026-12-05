#pragma once

#include "DoorTiming.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

class LockerService;
class TcpServer;
class AlarmService;

class DoorMonitor final : public QObject
{
    Q_OBJECT

public:
    DoorMonitor(TcpServer *server, LockerService *service, AlarmService *alarms,
                QObject *parent = nullptr,
                int monitorMs = DoorTiming::AutoCloseMs + DoorTiming::ReportGraceMs);
private:
    void updateCabinet(int index);

    struct Watch {
        QString cabinetId;
        QDeadlineTimer deadline;
        bool reported = false;
    };

    LockerService *service;
    AlarmService *alarms;
    const int monitorMs;
    QTimer timer;
    QHash<QString, Watch> watches;
};
