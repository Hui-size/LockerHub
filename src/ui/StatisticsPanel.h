#pragma once

#include <QWidget>

class QLabel;
class LockerRepository;
class LockerService;
class QPushButton;
class QSpinBox;
class QTableWidget;
class DailyActivityChart;

class StatisticsPanel final : public QWidget
{
    Q_OBJECT

public:
    StatisticsPanel(LockerRepository *repository, LockerService *service, QWidget *parent = nullptr);
    void reload();

private:
    void updateInventory();
    void updateActivity();
    void exportStatistics();

    LockerRepository *repository;
    LockerService *service;
    QTableWidget *inventory;
    QTableWidget *dwell;
    QSpinBox *threshold;
    DailyActivityChart *chart;
    QLabel *notice;
    QPushButton *exportDwell;
    QPushButton *activityExport;
};
