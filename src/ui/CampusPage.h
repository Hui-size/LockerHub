#ifndef LOCKERHUB_CAMPUSPAGE_H
#define LOCKERHUB_CAMPUSPAGE_H

#include <QWidget>

class CabinetSelection;
class QLabel;

class CampusPage : public QWidget
{
    Q_OBJECT

public:
    explicit CampusPage(CabinetSelection *selection, QWidget *parent = nullptr);

signals:
    void enterCabinetRequested();

private:
    void updateSummary();

    CabinetSelection *selection;
    QLabel *cabinetId = nullptr;
    QLabel *location = nullptr;
    QLabel *slotCount = nullptr;
};

#endif
