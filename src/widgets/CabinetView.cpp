#include "CabinetView.h"

#include <QFrame>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

constexpr int Rows = 4;
constexpr int Columns = 3;
constexpr std::array<int, Columns> ColumnX{32, 208, 625};

void addRoundedRect(QGraphicsScene &scene, const QRectF &rect, qreal radius,
                    const QBrush &brush, const QPen &pen = Qt::NoPen)
{
    QPainterPath outline;
    outline.addRoundedRect(rect, radius, radius);
    scene.addPath(outline, pen, brush)->setAcceptedMouseButtons(Qt::NoButton);
}

QGraphicsSimpleTextItem *drawCabinet(QGraphicsScene &scene)
{
    addRoundedRect(scene, QRectF(22, 24, 793, 451), 15, QColor("#C5D1DD"));
    addRoundedRect(scene, QRectF(65, 434, 88, 36), 4, QColor("#253747"));
    addRoundedRect(scene, QRectF(665, 434, 88, 36), 4, QColor("#253747"));

    QLinearGradient steel(0, 15, 0, 453);
    steel.setColorAt(0, QColor("#354C61"));
    steel.setColorAt(1, QColor("#162C40"));
    addRoundedRect(scene, QRectF(14, 14, 795, 445), 14, steel, QPen(QColor("#142B40"), 2));
    addRoundedRect(scene, QRectF(24, 25, 775, 411), 8, QColor("#253C51"));
    addRoundedRect(scene, QRectF(25, 49, 773, 5), 2, QColor("#536B7E"));
    addRoundedRect(scene, QRectF(386, 63, 227, 368), 8, QColor("#344C5E"));

    auto *cabinetId = scene.addSimpleText(QString());
    QFont font(QStringLiteral("Consolas"));
    font.setPixelSize(16);
    font.setBold(true);
    cabinetId->setFont(font);
    cabinetId->setBrush(QColor("#D8E4EE"));
    cabinetId->setPos(33, 29);
    return cabinetId;
}

QWidget *buildTouchPanel()
{
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("touchScreen"));
    panel->setFixedSize(204, 230);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(16, 20, 16, 20);
    layout->setSpacing(8);

    auto *title = new QLabel(QObject::tr("模拟触屏"), panel);
    title->setObjectName(QStringLiteral("touchTitle"));
    auto *status = new QLabel(QObject::tr("业务入口待实现"), panel);
    status->setObjectName(QStringLiteral("touchStatus"));
    layout->addWidget(title);
    layout->addWidget(status);
    layout->addStretch();

    auto *deposit = new QPushButton(QObject::tr("存件"), panel);
    deposit->setObjectName(QStringLiteral("touchDepositButton"));
    deposit->setEnabled(false);
    layout->addWidget(deposit);

    auto *pickup = new QPushButton(QObject::tr("取件"), panel);
    pickup->setObjectName(QStringLiteral("touchPickupButton"));
    pickup->setEnabled(false);
    layout->addWidget(pickup);
    return panel;
}

} // namespace

CabinetView::CabinetView(const PreviewLockers &lockers, QWidget *parent)
    : QGraphicsView(parent)
{
    setObjectName(QStringLiteral("cabinetView"));
    setAccessibleDescription(tr("用方向键移动焦点，按回车或空格查看格口详情。"));
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setRenderHint(QPainter::Antialiasing);
    setBackgroundBrush(QColor("#E6EDF3"));
    setMinimumWidth(0);

    auto *cabinetScene = new QGraphicsScene(QRectF(0, 0, 827, 485), this);
    setScene(cabinetScene);
    cabinetLabel = drawCabinet(*cabinetScene);
    auto *screen = cabinetScene->addWidget(buildTouchPanel());
    screen->setPos(397, 126);

    // 格口按列编号；绘制、命中和键盘移动都使用同一列与行的顺序。
    for (int index = 0; index < static_cast<int>(lockers.size()); ++index) {
        auto *door = new DoorItem(lockers.at(index));
        door->setPos(ColumnX.at(index / Rows), 65 + (index % Rows) * 91);
        cabinetScene->addItem(door);
        doors.at(index) = door;
        connect(door, &DoorItem::activated, this, [this, index] {
            setFocus(Qt::MouseFocusReason);
            selectDoor(index);
        });
    }
    setCabinetId(QStringLiteral("A01"));
}

void CabinetView::setCabinetId(const QString &id)
{
    if (cabinetId == id) {
        return;
    }
    cabinetId = id;
    cabinetLabel->setText(QStringLiteral("LOCKERHUB    /    %1").arg(cabinetId));
    setAccessibleName(tr("%1 柜门预览").arg(cabinetId));
    if (selectedIndex >= 0) {
        doors.at(selectedIndex)->setSelectedDoor(false);
        selectedIndex = -1;
    }
    setKeyboardIndex(0);
    for (auto *door : doors) {
        door->setCabinetId(cabinetId);
    }
}

void CabinetView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    fitCabinet();
}

void CabinetView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    fitCabinet();
}

void CabinetView::fitCabinet()
{
    fitInView(sceneRect(), Qt::KeepAspectRatio);
}

void CabinetView::focusInEvent(QFocusEvent *event)
{
    QGraphicsView::focusInEvent(event);
    doors.at(keyboardIndex)->setKeyboardTarget(true);
}

void CabinetView::focusOutEvent(QFocusEvent *event)
{
    doors.at(keyboardIndex)->setKeyboardTarget(false);
    QGraphicsView::focusOutEvent(event);
}

void CabinetView::keyPressEvent(QKeyEvent *event)
{
    const int column = keyboardIndex / Rows;
    const int row = keyboardIndex % Rows;
    switch (event->key()) {
    case Qt::Key_Up: setKeyboardIndex(column * Rows + qMax(0, row - 1)); break;
    case Qt::Key_Down: setKeyboardIndex(column * Rows + qMin(Rows - 1, row + 1)); break;
    case Qt::Key_Left: setKeyboardIndex(qMax(0, column - 1) * Rows + row); break;
    case Qt::Key_Right: setKeyboardIndex(qMin(Columns - 1, column + 1) * Rows + row); break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space: selectDoor(keyboardIndex); break;
    default:
        QGraphicsView::keyPressEvent(event);
        return;
    }
    event->accept();
}

void CabinetView::setKeyboardIndex(int index)
{
    doors.at(keyboardIndex)->setKeyboardTarget(false);
    keyboardIndex = index;
    doors.at(keyboardIndex)->setKeyboardTarget(hasFocus());
}

void CabinetView::selectDoor(int index)
{
    setKeyboardIndex(index);
    if (selectedIndex == index) {
        return;
    }
    if (selectedIndex >= 0) {
        doors.at(selectedIndex)->setSelectedDoor(false);
    }
    selectedIndex = index;
    auto *door = doors.at(index);
    door->setSelectedDoor(true);
    emit doorSelected(door->number());
}
