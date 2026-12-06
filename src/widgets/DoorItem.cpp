#include "DoorItem.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGraphicsSceneMouseEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPropertyAnimation>
#include <QTransform>

namespace {

QColor occupancyColor(OccupancyState value)
{
    if (value == OccupancyState::Empty) {
        return QColor("#0F766E");
    }
    return value == OccupancyState::Occupied ? QColor("#D97706") : QColor("#94A3B8");
}

} // namespace

DoorItem::DoorItem(const Locker &locker, QGraphicsItem *parent)
    : QGraphicsObject(parent), locker(locker),
      animation(new QPropertyAnimation(this, "opening", this))
{
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::PointingHandCursor);
    updateLocker(locker, false, false);
}

void DoorItem::updateLocker(const Locker &value, bool offline, bool animate)
{
    locker = value;
    setObjectName(locker.id);
    setToolTip(QStringLiteral("%1 · %2 · %3 · %4").arg(
        locker.id, lockerSizeText(locker.size), occupancyStateText(locker.state.occupancy),
        offline ? tr("离线") : doorStateText(locker.state.door)));
    const DoorVisualState target{locker.state.door == DoorState::Open, false,
                                 locker.state.health == LockerHealth::Fault, offline};
    if (animate) {
        setVisualState(target);
    } else {
        resetVisualState(target);
    }
}

QRectF DoorItem::boundingRect() const
{
    return {0, 0, 166, 84};
}

void DoorItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF door = boundingRect().adjusted(2, 2, -2, -2);
    if (openingAmount > 0) {
        painter->setPen(QPen(QColor("#658196"), 1.5));
        painter->setBrush(QColor("#172B3E"));
        painter->drawRoundedRect(door, 6, 6);
        painter->setPen(QPen(QColor("#3C596B"), 1.5));
        painter->drawLine(door.bottomLeft() + QPointF(8, -8),
                          door.bottomRight() + QPointF(-8, -8));

        // 铰链侧固定，外侧向内收窄，整个动画保持原有格口命中范围。
        const qreal shift = door.width() * 0.54 * openingAmount;
        const qreal inset = 11 * openingAmount;
        const QPolygonF face{door.topLeft(), door.topRight(),
                             door.bottomRight(), door.bottomLeft()};
        const QPolygonF pose{door.topLeft(), door.topRight() + QPointF(-shift, inset),
                             door.bottomRight() + QPointF(-shift, -inset), door.bottomLeft()};
        QTransform projection;
        if (QTransform::quadToQuad(face, pose, projection)) {
            painter->save();
            painter->setWorldTransform(projection, true);
            paintFace(painter, door);
            painter->restore();
        }
    } else {
        paintFace(painter, door);
    }
    paintFeedback(painter, door);
    if (keyboardTarget) {
        painter->setPen(QPen(openingAmount > 0.5 ? QColor("#5BD9C3") : QColor("#123B52"),
                             1.5, Qt::DashLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(door.adjusted(4, 4, -4, -4), 4, 4);
    }
    painter->restore();
}

void DoorItem::paintFace(QPainter *painter, const QRectF &door) const
{
    QLinearGradient enamel(0, door.top(), 0, door.bottom());
    enamel.setColorAt(0, selected ? QColor("#F0FDFA") : QColor("#F8FAFC"));
    enamel.setColorAt(0.54, selected ? QColor("#E4F7F3") : QColor("#EDF2F6"));
    enamel.setColorAt(1, selected ? QColor("#CDEFE9") : QColor("#CEDAE5"));
    const QColor border = selected || hovered ? QColor("#0F766E") : QColor("#A1AEBC");
    painter->setPen(QPen(border, selected || hovered ? 2.4 : 1.1));
    painter->setBrush(enamel);
    painter->drawRoundedRect(door, 6, 6);
    painter->setPen(QPen(QColor("#FFFFFF"), 1));
    painter->drawLine(door.topLeft() + QPointF(8, 3), door.topRight() + QPointF(-8, 3));

    QFont numberFont(QStringLiteral("Consolas"));
    numberFont.setPixelSize(27);
    numberFont.setBold(true);
    painter->setFont(numberFont);
    painter->setPen(QColor("#142B40"));
    painter->drawText(QRectF(14, 9, 66, 34), Qt::AlignVCenter,
                      QStringLiteral("%1").arg(locker.number, 2, 10, QLatin1Char('0')));

    QFont labelFont = QApplication::font();
    labelFont.setPixelSize(16);
    labelFont.setBold(true);
    painter->setFont(labelFont);
    painter->setPen(QColor("#42596D"));
    painter->drawText(QRectF(81, 10, 50, 28), Qt::AlignVCenter,
                      lockerSizeText(locker.size));

    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor("#52687C"));
    painter->drawRoundedRect(QRectF(140, 27, 9, 31), 4, 4);
    painter->setBrush(QColor("#93A5B4"));
    painter->drawRoundedRect(QRectF(142, 30, 2.5, 25), 1, 1);

    painter->setBrush(occupancyColor(locker.state.occupancy));
    painter->drawEllipse(QRectF(16, 60, 9, 9));
    painter->setPen(QColor("#253747"));
    painter->drawText(QRectF(32, 50, 90, 27), Qt::AlignVCenter,
                      occupancyStateText(locker.state.occupancy));
}

QString DoorItem::feedbackText() const
{
    if (state.offline) {
        return tr("离线");
    }
    if (state.fault) {
        return tr("故障");
    }
    if (state.pending) {
        return tr("待应答");
    }
    if (state.open) {
        return tr("开启");
    }
    return locker.state.door == DoorState::Unknown ? tr("未知") : tr("关闭");
}

void DoorItem::paintFeedback(QPainter *painter, const QRectF &door) const
{
    if (!state.offline && !state.fault && !state.pending && !state.open) {
        return;
    }
    QColor fill("#0F766E");
    if (state.offline) {
        fill = QColor("#475569");
    } else if (state.fault) {
        fill = QColor("#B91C1C");
    } else if (state.pending) {
        fill = QColor("#915909");
    }
    if (state.offline || state.fault || state.pending) {
        painter->setPen(QPen(fill, 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(door, 6, 6);
    }
    const QRectF flag(93, 52, 57, 23);
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawRoundedRect(flag, 5, 5);
    QFont font = QApplication::font();
    font.setPixelSize(14);
    font.setBold(true);
    painter->setFont(font);
    painter->setPen(Qt::white);
    painter->drawText(flag, Qt::AlignCenter, feedbackText());
}

void DoorItem::setOpening(qreal amount)
{
    openingAmount = amount;
    update();
}

void DoorItem::resetVisualState(DoorVisualState target)
{
    animation->stop();
    state = target;
    setOpening(target.open ? 1.0 : 0.0);
}

void DoorItem::setVisualState(DoorVisualState target)
{
    if (target.offline) {
        resetVisualState(target);
        return;
    }
    const bool changed = state.open != target.open;
    state = target;
    update();
    if (!changed) {
        return;
    }
    // 动画只改变绘制属性，从当前帧继续反向；动画完成不写回柜门状态。
    const qreal endpoint = target.open ? 1.0 : 0.0;
    animation->stop();
    if (qFuzzyCompare(openingAmount, endpoint)) {
        return;
    }
    animation->setStartValue(openingAmount);
    animation->setEndValue(endpoint);
    animation->setDuration(qMax(90, qRound(240 * qAbs(endpoint - openingAmount))));
    animation->start();
}

void DoorItem::setSelectedDoor(bool value)
{
    if (selected != value) {
        selected = value;
        update();
    }
}

void DoorItem::setKeyboardTarget(bool target)
{
    if (keyboardTarget != target) {
        keyboardTarget = target;
        update();
    }
}

void DoorItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
    hovered = true;
    update();
    QGraphicsObject::hoverEnterEvent(event);
}

void DoorItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
    hovered = false;
    update();
    QGraphicsObject::hoverLeaveEvent(event);
}

void DoorItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    event->accept();
}

void DoorItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (boundingRect().contains(event->pos())) {
        emit activated();
    }
    event->accept();
}
