#include "DoorItem.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGraphicsSceneMouseEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPropertyAnimation>
#include <QTransform>

QString previewSizeText(PreviewSize size)
{
    switch (size) {
    case PreviewSize::Small: return QCoreApplication::translate("CabinetPreview", "小型");
    case PreviewSize::Medium: return QCoreApplication::translate("CabinetPreview", "中型");
    case PreviewSize::Large: return QCoreApplication::translate("CabinetPreview", "大型");
    }
    return {};
}

QString previewStatusText(PreviewStatus status)
{
    switch (status) {
    case PreviewStatus::Available: return QCoreApplication::translate("CabinetPreview", "空闲");
    case PreviewStatus::Occupied: return QCoreApplication::translate("CabinetPreview", "占用");
    case PreviewStatus::Fault: return QCoreApplication::translate("CabinetPreview", "故障");
    case PreviewStatus::Unknown: return QCoreApplication::translate("CabinetPreview", "未知");
    }
    return {};
}

QColor previewStatusColor(PreviewStatus status)
{
    switch (status) {
    case PreviewStatus::Available: return QColor("#0F766E");
    case PreviewStatus::Occupied: return QColor("#D97706");
    case PreviewStatus::Fault: return QColor("#DC2626");
    case PreviewStatus::Unknown: return QColor("#94A3B8");
    }
    return {};
}

QString previewLockerId(int number, const QString &cabinetId)
{
    return QStringLiteral("%1-%2").arg(cabinetId).arg(number, 2, 10, QLatin1Char('0'));
}

DoorItem::DoorItem(LockerPreview locker, QGraphicsItem *parent)
    : QGraphicsObject(parent), locker(locker),
      animation(new QPropertyAnimation(this, "opening", this))
{
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::PointingHandCursor);
    setCabinetId(QStringLiteral("A01"));
}

void DoorItem::setCabinetId(const QString &id)
{
    setObjectName(previewLockerId(locker.number, id));
    setToolTip(QStringLiteral("%1 · %2 · %3").arg(
        objectName(), previewSizeText(locker.size), previewStatusText(locker.status)));
    resetVisualState({false, false, locker.status == PreviewStatus::Fault, false});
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
    enamel.setColorAt(1, selected ? QColor("#CDEFE9") : QColor("#DCE5EE"));
    const QColor border = selected || hovered ? QColor("#0F766E") : QColor("#A1AEBC");
    painter->setPen(QPen(border, selected || hovered ? 2.4 : 1.1));
    painter->setBrush(enamel);
    painter->drawRoundedRect(door, 6, 6);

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
                      previewSizeText(locker.size));

    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor("#52687C"));
    painter->drawRoundedRect(QRectF(140, 27, 9, 31), 4, 4);
    painter->setBrush(QColor("#93A5B4"));
    painter->drawRoundedRect(QRectF(142, 30, 2.5, 25), 1, 1);

    painter->setBrush(previewStatusColor(locker.status));
    painter->drawEllipse(QRectF(16, 60, 9, 9));
    painter->setPen(QColor("#253747"));
    painter->drawText(QRectF(32, 50, 90, 27), Qt::AlignVCenter,
                      previewStatusText(locker.status));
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
    return state.open ? tr("开启") : tr("关闭");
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
    if (!state.offline && state.fault && locker.status == PreviewStatus::Fault
        && openingAmount == 0) {
        // 关门时原有状态已显示故障，只需补充边框提示。
        return;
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
