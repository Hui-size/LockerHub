#pragma once

#include "../database/LockerRepository.h"

#include <QHash>
#include <QObject>

class LockerService;

class AlarmService final : public QObject
{
    Q_OBJECT

public:
    AlarmService(LockerService *lockers, LockerRepository *repository, QObject *parent = nullptr);
    void raise(const QString &cabinet, const QString &locker, const QString &code, const QString &reason);
    void resolve(const QString &cabinet, const QString &locker, const QString &code);
    bool confirm(const QString &id, const QString &note);
    QList<AlarmRecord> records(QString &error);
    QStringList openLockers(const QString &code) const;

signals:
    void changed();

private:
    void observeCabinet(int index);
    bool persist(const AlarmRecord &record);

    LockerService *lockers;
    LockerRepository *repository;
    QHash<QString, AlarmRecord> active;
    QString writeError;
};
