#pragma once

#include <QWidget>

class LockerRepository;
class LockerService;
class QScrollArea;
class QStackedWidget;
class StatisticsPanel;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QTabBar;
class QTableView;
class OperationalTableModel;
class OperationalFilterModel;

class OperationsPage final : public QWidget
{
    Q_OBJECT

public:
    OperationsPage(LockerRepository *repository, LockerService *service, QWidget *parent = nullptr);
    void reload();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void applyFilters();
    void openDetails();
    void exportRecords();

    LockerRepository *repository;
    OperationalTableModel *model;
    OperationalFilterModel *proxy;
    QTabBar *tabs;
    QStackedWidget *panels;
    QScrollArea *statisticsScroll;
    StatisticsPanel *statistics;
    QComboBox *cabinet;
    QComboBox *status;
    QLineEdit *parcel;
    QCheckBox *dateFilter;
    QDateEdit *from;
    QDateEdit *to;
    QTableView *table;
    QPushButton *details;
    QPushButton *exportButton;
    QLabel *notice;
    QString queryError;
};
