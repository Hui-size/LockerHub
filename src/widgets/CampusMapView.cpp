#include "CampusMapView.h"
#include <QKeyEvent>
#include "../ui/CabinetSelection.h"
#include "../services/LockerService.h"

#include <QButtonGroup>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <algorithm>

namespace {

// Coordinates are a fictional site plan, independent of connectivity or device data.
const QRectF MapBounds(0, 0, 800, 480);

void area(QGraphicsScene &scene, const QRectF &rect, qreal radius,
          const QColor &fill, const QColor &outline = Qt::transparent)
{
    QPainterPath path;
    path.addRoundedRect(rect, radius, radius);
    scene.addPath(path, QPen(outline, 1.5), fill);
}

void route(QGraphicsScene &scene, const QPainterPath &path, qreal width)
{
    scene.addPath(path, QPen(QColor("#CCD3CB"), width + 2, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
    scene.addPath(path, QPen(QColor("#FAF9F2"), width, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
}

void building(QGraphicsScene &scene, const QRectF &outline, const QColor &roof)
{
    area(scene, outline.translated(3, 4), 5, QColor("#C3CFC4"));
    area(scene, outline, 5, roof, QColor("#FFFFFF"));
}

void drawCampus(QGraphicsScene &scene)
{
    scene.setBackgroundBrush(QColor("#EAF0E5"));
    area(scene, QRectF(20, 23, 760, 434), 18, QColor("#E6EEDF"), QColor("#CDDCCB"));
    area(scene, QRectF(54, 74, 232, 196), 14, QColor("#D9E8DC"));
    area(scene, QRectF(529, 52, 218, 203), 14, QColor("#DDE9D5"));
    area(scene, QRectF(319, 322, 215, 104), 14, QColor("#E2E9D5"));

    QPainterPath mainRoad(QPointF(33, 294));
    mainRoad.lineTo(274, 294);
    mainRoad.cubicTo(345, 294, 381, 241, 435, 241);
    mainRoad.lineTo(765, 241);
    route(scene, mainRoad, 21);

    QPainterPath westRoad(QPointF(299, 44));
    westRoad.lineTo(299, 294);
    westRoad.quadTo(299, 342, 253, 387);
    westRoad.lineTo(217, 440);
    route(scene, westRoad, 14);

    QPainterPath eastRoad(QPointF(513, 45));
    eastRoad.lineTo(513, 226);
    eastRoad.quadTo(513, 273, 548, 316);
    eastRoad.lineTo(595, 436);
    route(scene, eastRoad, 14);

    QPainterPath canteenPath(QPointF(411, 254));
    canteenPath.lineTo(411, 330);
    route(scene, canteenPath, 10);

    const QColor academicRoof("#8CA69C");
    building(scene, QRectF(76, 93, 76, 43), academicRoof);
    building(scene, QRectF(170, 93, 91, 43), academicRoof);
    building(scene, QRectF(79, 205, 63, 39), academicRoof);
    building(scene, QRectF(179, 211, 78, 33), academicRoof);

    const QColor residenceRoof("#B0B796");
    building(scene, QRectF(544, 68, 57, 49), residenceRoof);
    building(scene, QRectF(618, 68, 66, 43), residenceRoof);
    building(scene, QRectF(691, 71, 38, 53), residenceRoof);
    building(scene, QRectF(558, 173, 59, 42), residenceRoof);
    building(scene, QRectF(647, 178, 77, 38), residenceRoof);

    building(scene, QRectF(345, 337, 64, 53), QColor("#BBAF8F"));
    building(scene, QRectF(454, 339, 56, 50), QColor("#BBAF8F"));

    area(scene, QRectF(63, 332, 140, 81), 18, QColor("#CADDD1"));
    area(scene, QRectF(79, 344, 108, 57), 14, QColor("#B3CCD0"), QColor("#D8E6E1"));
    area(scene, QRectF(638, 287, 100, 121), 13, QColor("#BED3B9"), QColor("#A4C1A6"));
    area(scene, QRectF(652, 299, 72, 95), 8, QColor("#CDE2C4"), QColor("#F9FCF7"));

    const QPointF trees[]{
        {36,113},{42,135},{58,63},{112,53},{203,56},{259,60},{328,71},{364,60},
        {430,86},{468,88},{548,39},{601,39},{712,42},{757,82},{765,172},{758,196},
        {37,349},{43,364},{223,326},{244,340},{329,397},{311,413},{557,410},
        {606,312},{625,323},{755,299},{762,317},{748,423},{630,435}
    };
    for (const auto &point : trees) {
        scene.addEllipse(QRectF(point.x() - 4, point.y() - 4, 8, 8),
                         Qt::NoPen, QColor("#9CBAA0"));
    }

    auto *north = scene.addSimpleText(QStringLiteral("↑ N"));
    north->setBrush(QColor("#416356"));
    north->setPos(742, 419);
}

QIcon pinIcon(const QColor &color)
{
    QPixmap pixmap(36, 44);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    QPainterPath marker;
    marker.moveTo(9, 21);
    marker.cubicTo(7, 17, 2, 12, 2, 8);
    marker.cubicTo(2, -1, 16, -1, 16, 8);
    marker.cubicTo(16, 12, 11, 17, 9, 21);
    painter.drawPath(marker);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(9, 8), 2.7, 2.7);
    return QIcon(pixmap);
}

} // namespace

CampusMapView::CampusMapView(CabinetSelection *selection, LockerService *service, QWidget *parent)
    : QGraphicsView(parent), selection(selection)
{
    setObjectName(QStringLiteral("campusMapView"));
    setAccessibleName(tr("虚构校园示意图"));
    setAccessibleDescription(tr("用方向键切换柜机，回车进入。"));
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    setBackgroundBrush(QColor("#EAF0E5"));
    setRenderHint(QPainter::Antialiasing);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *map = new QGraphicsScene(MapBounds, this);
    setScene(map);
    drawCampus(*map);

    auto *pins = new QButtonGroup(this);
    const auto &cabinets = selection->cabinets();
    for (int index = 0; index < cabinets.size(); ++index) {
        const auto &cabinet = cabinets.at(index);
        auto *pin = new QPushButton;
        pin->setProperty("campusPin", true);
        pin->setObjectName(cabinet.id + QStringLiteral("Pin"));
        pin->setAccessibleName(tr("%1 %2").arg(cabinet.id, cabinet.location));
        pin->setToolTip(tr("%1 · %2 · 状态未知").arg(cabinet.id, cabinet.location));
        pin->setCheckable(true);
        pin->setFocusPolicy(Qt::NoFocus);
        pin->setCursor(Qt::PointingHandCursor);
        pin->setIconSize(QSize(18, 22));
        pin->setFixedSize(144, 40);
        pins->addButton(pin, index);

        auto *proxy = map->addWidget(pin);
        proxy->setPos(cabinet.mapPosition - QPointF(pin->width() / 2.0, pin->height() / 2.0));
        auto *label = map->addSimpleText(cabinet.location);
        QFont labelFont = font();
        labelFont.setPixelSize(16);
        labelFont.setBold(true);
        label->setFont(labelFont);
        label->setBrush(QColor("#355448"));
        label->setPos(cabinet.mapPosition - QPointF(label->boundingRect().width() / 2, 48));
    }

    const auto updatePin = [this, service, pins](int index) {
        auto *pin = pins->button(index);
        const auto *cabinet = service->cabinetAt(index);
        if (!pin || !cabinet) {
            return;
        }
        QColor color("#627787");
        QString text = connectionStateText(cabinet->connection);
        if (cabinet->connection == ConnectionState::Online) {
            const bool fault = std::any_of(cabinet->lockers.cbegin(), cabinet->lockers.cend(),
                [](const Locker &locker) { return locker.state.health == LockerHealth::Fault; });
            color = fault ? QColor("#B91C1C") : QColor("#0F766E");
            if (fault) {
                text = tr("在线 · 故障");
            }
        }
        pin->setText(QStringLiteral("%1 %2").arg(cabinet->id, text));
        pin->setIcon(pinIcon(color));
        pin->setAccessibleName(tr("%1 %2 %3").arg(cabinet->id, cabinet->location, text));
        pin->setToolTip(pin->accessibleName());
    };
    for (int index = 0; index < cabinets.size(); ++index) {
        updatePin(index);
    }
    connect(service, &LockerService::cabinetChanged, this, updatePin);

    const auto highlight = [pins](int index) {
        if (auto *pin = pins->button(index)) {
            pin->setChecked(true);
        }
    };
    connect(pins, &QButtonGroup::idClicked, this, [this](int index) {
        setFocus(Qt::MouseFocusReason);
        this->selection->select(index);
    });
    connect(selection, &CabinetSelection::changed, this, highlight);
    highlight(selection->currentIndex());
}

void CampusMapView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    fitMap();
}

void CampusMapView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    fitMap();
}

void CampusMapView::keyPressEvent(QKeyEvent *event)
{
    const auto &cabinets = selection->cabinets();
    const int index = selection->currentIndex();
    if (!cabinets.isEmpty()) {
        int step = 0;
        switch (event->key()) {
        case Qt::Key_Left:
        case Qt::Key_Up: step = -1; break;
        case Qt::Key_Right:
        case Qt::Key_Down: step = 1; break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if (index >= 0)
                emit enterRequested();
            event->accept();
            return;
        default:
            QGraphicsView::keyPressEvent(event);
            return;
        }
        const int next = index < 0 ? 0 : (index + step + cabinets.size()) % cabinets.size();
        selection->select(next);
        const QPointF position = cabinets.at(next).mapPosition;
        ensureVisible(QRectF(position - QPointF(72, 52), QSizeF(144, 76)), 12, 12);
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void CampusMapView::zoomBy(qreal factor)
{
    const QPointF center = mapToScene(viewport()->rect().center());
    zoom = qBound(1.0, zoom * factor, 2.0);
    fitMap();
    centerOn(center);
}

void CampusMapView::resetView()
{
    zoom = 1.0;
    fitMap();
    centerOn(sceneRect().center());
}

void CampusMapView::fitMap()
{
    fitInView(sceneRect(), Qt::KeepAspectRatio);
    scale(zoom, zoom);
}
