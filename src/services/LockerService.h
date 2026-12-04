#ifndef LOCKERHUB_LOCKERSERVICE_H
#define LOCKERHUB_LOCKERSERVICE_H

#include "../models/LockerDomain.h"

#include <QObject>
#include <QSet>
#include <optional>

class LockerService : public QObject
{
    Q_OBJECT

public:
    explicit LockerService(QObject *parent = nullptr);

    const QList<Cabinet> &cabinets() const { return inventory; }
    const Cabinet *cabinetAt(int index) const;
    std::optional<int> availableCount(const Cabinet &cabinet) const;
    void setAllocationHolds(const std::optional<QSet<QString>> &held);
    bool isAllocationHeld(const QString &lockerId) const;

    bool applySnapshot(const QString &cabinetId, const QList<LockerUpdate> &updates,
                       const QDateTime &receivedAt);
    bool applyState(const QString &cabinetId, const LockerUpdate &update,
                    const QDateTime &receivedAt);
    bool markOffline(const QString &cabinetId);

signals:
    void lockerChanged(int cabinetIndex, int lockerIndex);
    void cabinetChanged(int cabinetIndex);

private:
    int findCabinet(const QString &id) const;
    static int findLocker(const Cabinet &cabinet, const QString &id);

    QList<Cabinet> inventory;
    std::optional<QSet<QString>> allocationHolds = QSet<QString>{};
};

#endif
