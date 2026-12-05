#pragma once

#include <QWidget>

class LockerRepository;
struct Cabinet;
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
    OperationsPage(LockerRepository *repository, const QList<Cabinet> &cabinets, QWidget *parent = nullptr);
    void reload();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void applyFilters();
    void openDetails();

    LockerRepository *repository;
    OperationalTableModel *model;
    OperationalFilterModel *proxy;
    QTabBar *tabs;
    QComboBox *cabinet;
    QComboBox *status;
    QLineEdit *parcel;
    QCheckBox *dateFilter;
    QDateEdit *from;
    QDateEdit *to;
    QTableView *table;
    QPushButton *details;
    QLabel *notice;
    QString queryError;
};
