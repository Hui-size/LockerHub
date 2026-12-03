#ifndef LOCKERHUB_CAMPUSPAGE_H
#define LOCKERHUB_CAMPUSPAGE_H

#include <QWidget>

class CabinetSelection;
class LockerService;
class QLabel;

class CampusPage : public QWidget
{
    Q_OBJECT

public:
    explicit CampusPage(CabinetSelection *selection, LockerService *service, QWidget *parent = nullptr);

signals:
    void enterCabinetRequested();

private:
    void updateSummary();

    CabinetSelection *selection;
    LockerService *service;
    QLabel *cabinetId = nullptr;
    QLabel *location = nullptr;
    QLabel *slotCount = nullptr;
    QLabel *connection = nullptr;
    QLabel *available = nullptr;
    QLabel *reported = nullptr;
    QLabel *faultCount = nullptr;
};

#endif
