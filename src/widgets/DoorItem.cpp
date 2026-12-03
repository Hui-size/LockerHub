#include "DoorItem.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGraphicsSceneMouseEvent>
#include <QLinearGradient>
#include <QPainter>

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

QString previewLockerId(int number)
{
    return QStringLiteral("A01-%1").arg(number, 2, 10, QLatin1Char('0'));
}

DoorItem::DoorItem(LockerPreview locker, QGraphicsItem *parent)
    : QGraphicsObject(parent), locker(locker)
{
    setObjectName(previewLockerId(locker.number));
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::PointingHandCursor);
    setToolTip(QStringLiteral("%1 · %2 · %3").arg(
        objectName(), previewSizeText(locker.size), previewStatusText(locker.status)));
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
    QLinearGradient enamel(0, door.top(), 0, door.bottom());
    enamel.setColorAt(0, selected ? QColor("#F0FDFA") : QColor("#F8FAFC"));
    enamel.setColorAt(1, selected ? QColor("#CDEFE9") : QColor("#DCE5EE"));
    const QColor border = selected || hovered ? QColor("#0F766E") : QColor("#A1AEBC");
    painter->setPen(QPen(border, selected || hovered ? 2.4 : 1.1));
    painter->setBrush(enamel);
    painter->drawRoundedRect(door, 6, 6);

    if (keyboardTarget) {
        painter->setPen(QPen(QColor("#123B52"), 1.5, Qt::DashLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(door.adjusted(4, 4, -4, -4), 4, 4);
    }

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
    painter->restore();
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
