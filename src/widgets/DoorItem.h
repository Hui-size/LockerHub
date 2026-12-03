#ifndef LOCKERHUB_DOORITEM_H
#define LOCKERHUB_DOORITEM_H

#include <QGraphicsObject>

enum class PreviewStatus { Available, Occupied, Fault, Unknown };
enum class PreviewSize { Small, Medium, Large };

struct LockerPreview
{
    int number;
    PreviewSize size;
    PreviewStatus status;
};

QString previewSizeText(PreviewSize size);
QString previewStatusText(PreviewStatus status);
QColor previewStatusColor(PreviewStatus status);
QString previewLockerId(int number);

class DoorItem : public QGraphicsObject
{
    Q_OBJECT

public:
    explicit DoorItem(LockerPreview locker, QGraphicsItem *parent = nullptr);

    int number() const { return locker.number; }
    QRectF boundingRect() const override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;
    void setSelectedDoor(bool selected);
    void setKeyboardTarget(bool target);

signals:
    void activated();

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;

private:
    LockerPreview locker;
    bool hovered = false;
    bool selected = false;
    bool keyboardTarget = false;
};

#endif
