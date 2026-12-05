#pragma once

#include "../database/LockerRepository.h"

#include <QWidget>

class AlarmService;
class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;

class AlarmPage final : public QWidget
{
    Q_OBJECT

public:
    AlarmPage(AlarmService *service, const QList<Cabinet> &cabinets, QWidget *parent = nullptr);

signals:
    void locateRequested(const QString &cabinet, const QString &locker);

private:
    void reload();
    void updateSelection();
    void confirmSelection();
    const AlarmRecord *selected() const;

    AlarmService *service;
    QComboBox *cabinet;
    QComboBox *status;
    QComboBox *type;
    QTableWidget *table;
    QLabel *summary;
    QLabel *details;
    QPushButton *confirm;
    QPushButton *locate;
    QList<AlarmRecord> visibleRecords;
};
