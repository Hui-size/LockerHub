#include "LockerTableModel.h"
#include "../services/LockerService.h"

#include <QStringList>

LockerTableModel::LockerTableModel(LockerService *service, QObject *parent)
    : QAbstractTableModel(parent), service(service)
{
    connect(service, &LockerService::lockerChanged, this, [this](int cabinet, int row) {
        if (cabinet == cabinetIndex) {
            emit dataChanged(index(row, 2), index(row, 5), {Qt::DisplayRole, DoorRole,
                                                            OccupancyRole, HealthRole, StaleRole});
        }
    });
    connect(service, &LockerService::cabinetChanged, this, [this](int cabinet) {
        if (cabinet != cabinetIndex) {
            return;
        }
        const auto latest = this->service->cabinetAt(cabinet)->connection;
        if ((latest == ConnectionState::Offline) != (connection == ConnectionState::Offline)) {
            connection = latest;
            emit dataChanged(index(0, 2), index(rowCount() - 1, 5), {Qt::DisplayRole, StaleRole});
        }
        connection = latest;
    });
}

void LockerTableModel::setCabinetIndex(int index)
{
    if (cabinetIndex == index) {
        return;
    }
    beginResetModel();
    const auto *cabinet = service->cabinetAt(index);
    cabinetIndex = cabinet ? index : -1;
    connection = cabinet ? cabinet->connection : ConnectionState::Unknown;
    endResetModel();
}

int LockerTableModel::rowCount(const QModelIndex &parent) const
{
    const auto *cabinet = service->cabinetAt(cabinetIndex);
    return !parent.isValid() && cabinet ? static_cast<int>(cabinet->lockers.size()) : 0;
}

int LockerTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 6;
}

QVariant LockerTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() ||
        !checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const auto *cabinet = service->cabinetAt(cabinetIndex);
    const auto &locker = cabinet->lockers.at(index.row());
    const bool stale = cabinet->connection == ConnectionState::Offline && locker.receivedAt.isValid();

    switch (role) {
    case LockerIdRole: return locker.id;
    case DoorRole: return static_cast<int>(locker.state.door);
    case OccupancyRole: return static_cast<int>(locker.state.occupancy);
    case HealthRole: return static_cast<int>(locker.state.health);
    case StaleRole: return stale;
    case Qt::DisplayRole: break;
    default: return {};
    }

    const QString suffix = stale ? tr("（过期）") : QString();
    switch (index.column()) {
    case 0: return locker.id;
    case 1: return lockerSizeText(locker.size);
    case 2: return doorStateText(locker.state.door) + suffix;
    case 3: return occupancyStateText(locker.state.occupancy) + suffix;
    case 4: return lockerHealthText(locker.state.health) + suffix;
    case 5: return receivedAtText(locker.receivedAt) + suffix;
    }
    return {};
}

QVariant LockerTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
        const QStringList columns{tr("格口"), tr("规格"), tr("柜门状态"),
                                  tr("占用状态"), tr("设备健康"), tr("最近上报")};
        return columns.value(section);
    }
    return QAbstractTableModel::headerData(section, orientation, role);
}

QHash<int, QByteArray> LockerTableModel::roleNames() const
{
    auto roles = QAbstractTableModel::roleNames();
    roles[LockerIdRole] = "lockerId";
    roles[DoorRole] = "doorState";
    roles[OccupancyRole] = "occupancyState";
    roles[HealthRole] = "health";
    roles[StaleRole] = "stale";
    return roles;
}
