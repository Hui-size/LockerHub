#ifndef LOCKERHUB_CABINETPAGE_H
#define LOCKERHUB_CABINETPAGE_H

#include <QWidget>

class QLabel;
class QComboBox;
class QStackedWidget;
class CabinetSelection;
class CabinetView;

class CabinetPage : public QWidget
{
    Q_OBJECT

public:
    explicit CabinetPage(CabinetSelection *selection, QWidget *parent = nullptr);

private:
    QWidget *createDetails(QWidget *parent);
    void showDetails(int number);
    void updateCabinet();

    CabinetSelection *selection;
    CabinetView *view = nullptr;
    QComboBox *chooser = nullptr;
    QLabel *title = nullptr;
    QStackedWidget *details = nullptr;
    QLabel *lockerId = nullptr;
    QLabel *sizeValue = nullptr;
    QLabel *occupancyValue = nullptr;
    QLabel *doorValue = nullptr;
    QLabel *healthValue = nullptr;
};

#endif
