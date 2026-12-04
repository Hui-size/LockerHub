#ifndef LOCKERHUB_CABINETPAGE_H
#define LOCKERHUB_CABINETPAGE_H

#include <QWidget>

class QLabel;
class QComboBox;
class QStackedWidget;
class CabinetSelection;
class CabinetView;
class LockerService;
class LockerTableModel;
class LockerRepository;

class CabinetPage : public QWidget
{
    Q_OBJECT

public:
    explicit CabinetPage(CabinetSelection *selection, LockerService *service,
                         LockerRepository *repository, QWidget *parent = nullptr);

private:
    QWidget *createDetails(QWidget *parent);
    void showDetails(int number);
    void updateCabinet();
    void showLockerTable();

    CabinetSelection *selection;
    LockerTableModel *tableModel;
    LockerRepository *repository;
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
