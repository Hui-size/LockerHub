#ifndef LOCKERHUB_CABINETSELECTION_H
#define LOCKERHUB_CABINETSELECTION_H

#include "../models/LockerDomain.h"

#include <QObject>

class LockerService;

class CabinetSelection : public QObject
{
    Q_OBJECT

public:
    explicit CabinetSelection(LockerService *service, QObject *parent = nullptr);

    const QList<Cabinet> &cabinets() const;
    int currentIndex() const { return selectedIndex; }
    const Cabinet *current() const;

public slots:
    void select(int index);

signals:
    void changed(int index);

private:
    LockerService *service;
    int selectedIndex = -1;
};

#endif
