#pragma once

#include "../models/LockerDomain.h"

#include <QObject>
#include <QElapsedTimer>

class CommandTracker;
class LockerRepository;
class LockerService;

struct ParcelRequestResult
{
    QString lockerId;
    QString error;
    QString operationId = {};
};

class ParcelService final : public QObject
{
    Q_OBJECT

public:
    ParcelService(LockerService *lockers, LockerRepository *repository, CommandTracker *commands,
                  QObject *parent = nullptr);
    const QList<Cabinet> &cabinets() const;
    ParcelRequestResult startDeposit(const QString &number, LockerSize requiredSize, const QString &targetCabinet);
    ParcelRequestResult startPickup(const QString &code);
    QString operationStatus(const QString &lockerId, const QString &operationId) const;

signals:
    void statusChanged();
    void depositCompleted(const QString &parcelId, const QString &lockerId, const QString &code);

private:
    LockerService *lockers;
    LockerRepository *repository;
    CommandTracker *commands;
    QElapsedTimer pickupClock;
    QList<qint64> failedPickups;
};
