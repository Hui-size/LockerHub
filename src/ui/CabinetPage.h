#ifndef LOCKERHUB_CABINETPAGE_H
#define LOCKERHUB_CABINETPAGE_H

#include <QWidget>
#include "../models/LockerDomain.h"

class QLabel;
class QComboBox;
class QStackedWidget;
class CabinetSelection;
class CabinetView;
class LockerService;
class LockerTableModel;
class LockerRepository;
class CommandTracker;
class QPushButton;

class CabinetPage : public QWidget
{
    Q_OBJECT

public:
    explicit CabinetPage(CabinetSelection *selection, LockerService *service,
                         LockerRepository *repository, CommandTracker *commands, QWidget *parent = nullptr);
    void locateLocker(const QString &id);

signals:
    void depositRequested();
    void pickupRequested();

private:
    QWidget *createDetails(QWidget *parent);
    void showDetails(int number);
    void updateCabinet();
    void showLockerTable();
    void refreshMaintenance();
    void confirmMaintenance(DoorState target);

    CabinetSelection *selection;
    LockerTableModel *tableModel;
    LockerRepository *repository;
    CommandTracker *commands;
    QPushButton *maintenanceOpen = nullptr;
    QPushButton *maintenanceClose = nullptr;
    QLabel *maintenanceStatus = nullptr;
    int selectedLocker = 0;
    CabinetView *view = nullptr;
    QComboBox *chooser = nullptr;
    QLabel *title = nullptr;
    QLabel *connection = nullptr;
    QStackedWidget *details = nullptr;
    QLabel *lockerId = nullptr;
    QLabel *sizeValue = nullptr;
    QLabel *occupancyValue = nullptr;
    QLabel *doorValue = nullptr;
    QLabel *healthValue = nullptr;
    QLabel *reportedValue = nullptr;
    QLabel *historyValue = nullptr;
};

#endif
