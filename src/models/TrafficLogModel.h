#pragma once

#include "Protocol.h"

#include <QAbstractTableModel>
#include <deque>

class TcpServer;

class TrafficLogModel final : public QAbstractTableModel
{
    Q_OBJECT

public:
    static constexpr int Capacity = 2000;
    enum Role { DirectionRole = Qt::UserRole, TypeRole, DeviceRole, CorrelationRole, DetailRole };

    explicit TrafficLogModel(TcpServer *server, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    struct Entry {
        QDateTime observed;
        bool outgoing;
        QString type, cabinet, correlation, result, detail;
        qint64 sequence;
    };

    void append(Entry entry);
    std::deque<Entry> entries;
};
