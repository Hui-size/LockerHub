#ifndef LOCKERHUB_LOCKERTABLEMODEL_H
#define LOCKERHUB_LOCKERTABLEMODEL_H

#include "LockerDomain.h"

#include <QAbstractTableModel>

class LockerService;

class LockerTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Roles { LockerIdRole = Qt::UserRole + 1, DoorRole, OccupancyRole, HealthRole, StaleRole };

    explicit LockerTableModel(LockerService *service, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

public slots:
    void setCabinetIndex(int index);

private:
    LockerService *service;
    int cabinetIndex = -1;
    ConnectionState connection = ConnectionState::Unknown;
};

#endif
