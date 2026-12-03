#ifndef LOCKERHUB_DOORITEM_H
#define LOCKERHUB_DOORITEM_H

#include <QGraphicsObject>

class QPropertyAnimation;

enum class PreviewStatus { Available, Occupied, Fault, Unknown };
enum class PreviewSize { Small, Medium, Large };

struct LockerPreview
{
    int number;
    PreviewSize size;
    PreviewStatus status;
};

struct DoorVisualState
{
    bool open = false;
    bool pending = false;
    bool fault = false;
    bool offline = false;
};

QString previewSizeText(PreviewSize size);
QString previewStatusText(PreviewStatus status);
QColor previewStatusColor(PreviewStatus status);
QString previewLockerId(int number, const QString &cabinetId = QStringLiteral("A01"));

class DoorItem : public QGraphicsObject
{
    Q_OBJECT
    Q_PROPERTY(qreal opening READ opening WRITE setOpening)

public:
    explicit DoorItem(LockerPreview locker, QGraphicsItem *parent = nullptr);

    int number() const { return locker.number; }
    qreal opening() const { return openingAmount; }
    DoorVisualState visualState() const { return state; }
    QString feedbackText() const;
    QRectF boundingRect() const override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;
    void setSelectedDoor(bool selected);
    void setKeyboardTarget(bool target);
    void setCabinetId(const QString &id);
    void setVisualState(DoorVisualState target);
    void resetVisualState(DoorVisualState target = {});

signals:
    void activated();

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;

private:
    void setOpening(qreal amount);
    void paintFace(QPainter *painter, const QRectF &door) const;
    void paintFeedback(QPainter *painter, const QRectF &door) const;

    LockerPreview locker;
    DoorVisualState state;
    QPropertyAnimation *animation;
    qreal openingAmount = 0;
    bool hovered = false;
    bool selected = false;
    bool keyboardTarget = false;
};

#endif
