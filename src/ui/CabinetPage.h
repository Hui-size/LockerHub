#ifndef LOCKERHUB_CABINETPAGE_H
#define LOCKERHUB_CABINETPAGE_H

#include <QWidget>

class QLabel;
class QStackedWidget;

class CabinetPage : public QWidget
{
    Q_OBJECT

public:
    explicit CabinetPage(QWidget *parent = nullptr);

private:
    QWidget *createDetails(QWidget *parent);
    void showDetails(int number);

    QStackedWidget *details = nullptr;
    QLabel *lockerId = nullptr;
    QLabel *sizeValue = nullptr;
    QLabel *occupancyValue = nullptr;
    QLabel *doorValue = nullptr;
    QLabel *healthValue = nullptr;
};

#endif
