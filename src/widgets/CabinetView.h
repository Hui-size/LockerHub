#ifndef LOCKERHUB_CABINETVIEW_H
#define LOCKERHUB_CABINETVIEW_H

#include "DoorItem.h"

#include <QGraphicsView>
#include <array>

class QGraphicsSimpleTextItem;

class CabinetView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit CabinetView(QWidget *parent = nullptr);
    void setCabinet(const Cabinet &cabinet);
    void updateLocker(const Cabinet &cabinet, int row);
    void updateConnection(const Cabinet &cabinet);
    void selectDoor(int index);
    void setParcelActionsEnabled(bool enabled);

signals:
    void doorSelected(int number);
    void depositRequested();
    void pickupRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void fitCabinet();
    void setKeyboardIndex(int index);

    std::array<DoorItem *, 12> doors{};
    QGraphicsSimpleTextItem *cabinetLabel = nullptr;
    QWidget *touchPanel = nullptr;
    QString cabinetId;
    ConnectionState connection = ConnectionState::Unknown;
    int selectedIndex = -1;
    int keyboardIndex = 0;
};

#endif
