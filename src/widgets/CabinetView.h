#ifndef LOCKERHUB_CABINETVIEW_H
#define LOCKERHUB_CABINETVIEW_H

#include "DoorItem.h"

#include <QGraphicsView>
#include <array>

using PreviewLockers = std::array<LockerPreview, 12>;

class QGraphicsSimpleTextItem;

class CabinetView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit CabinetView(const PreviewLockers &lockers, QWidget *parent = nullptr);
    void setCabinetId(const QString &id);

signals:
    void doorSelected(int number);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void fitCabinet();
    void selectDoor(int index);
    void setKeyboardIndex(int index);

    std::array<DoorItem *, 12> doors{};
    QGraphicsSimpleTextItem *cabinetLabel = nullptr;
    QString cabinetId;
    int selectedIndex = -1;
    int keyboardIndex = 0;
};

#endif
