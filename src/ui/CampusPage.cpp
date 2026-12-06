#include "CampusPage.h"
#include "CabinetSelection.h"
#include "../services/LockerService.h"
#include "../widgets/CampusMapView.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <algorithm>

CampusPage::CampusPage(CabinetSelection *selection, LockerService *service, QWidget *parent)
    : QWidget(parent), selection(selection), service(service)
{
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(16);

    auto *heading = new QHBoxLayout;
    auto *title = new QLabel(tr("校园分布"), this);
    title->setObjectName(QStringLiteral("cabinetTitle"));
    auto *badge = new QLabel(tr("虚构校园示意图"), this);
    badge->setObjectName(QStringLiteral("previewBadge"));
    heading->addWidget(title);
    heading->addWidget(badge);
    heading->addStretch();

    auto *zoomOut = new QPushButton(tr("缩小"), this);
    auto *zoomIn = new QPushButton(tr("放大"), this);
    zoomIn->setObjectName(QStringLiteral("zoomCampusIn"));
    zoomOut->setObjectName(QStringLiteral("zoomCampusOut"));
    auto *reset = new QPushButton(tr("重置视图"), this);
    reset->setObjectName(QStringLiteral("resetCampusMap"));
    heading->addWidget(zoomOut);
    heading->addWidget(zoomIn);
    heading->addWidget(reset);
    page->addLayout(heading);

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    auto *mapPanel = new QFrame(this);
    mapPanel->setObjectName(QStringLiteral("campusMapPanel"));
    auto *mapLayout = new QVBoxLayout(mapPanel);
    mapLayout->setContentsMargins(0, 0, 0, 0);
    mapLayout->setSpacing(0);
    auto *map = new CampusMapView(selection, service, mapPanel);
    mapLayout->addWidget(map, 1);
    auto *legend = new QLabel(tr("选择图钉查看柜机状态"), mapPanel);
    legend->setObjectName(QStringLiteral("campusLegend"));
    legend->setText(tr("点击图钉，或按 Tab 进入地图后用方向键选柜、回车进入柜机。"));
    legend->setWordWrap(true);
    mapLayout->addWidget(legend);
    body->addWidget(mapPanel, 7);

    auto *detail = new QFrame(this);
    detail->setObjectName(QStringLiteral("cabinetDetailPanel"));
    auto *detailScroll = new QScrollArea(this);
    detailScroll->setFrameShape(QFrame::NoFrame);
    detailScroll->setWidgetResizable(true);
    detailScroll->setMinimumWidth(250);
    detailScroll->setWidget(detail);
    auto *summary = new QVBoxLayout(detail);
    summary->setContentsMargins(16, 14, 16, 14);
    summary->setSpacing(10);
    auto *summaryTitle = new QLabel(tr("柜机状态"), detail);
    summaryTitle->setObjectName(QStringLiteral("detailTitle"));
    summary->addWidget(summaryTitle);

    cabinetId = new QLabel(detail);
    cabinetId->setObjectName(QStringLiteral("mapCabinetId"));
    summary->addWidget(cabinetId);
    location = new QLabel(detail);
    location->setObjectName(QStringLiteral("mapCabinetLocation"));
    location->setWordWrap(true);
    summary->addWidget(location);

    auto *form = new QFormLayout;
    form->setSpacing(8);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    slotCount = new QLabel(detail);
    slotCount->setObjectName(QStringLiteral("mapLockerCount"));
    form->addRow(tr("格口数量"), slotCount);
    connection = new QLabel(detail);
    connection->setObjectName(QStringLiteral("mapConnection"));
    available = new QLabel(detail);
    available->setObjectName(QStringLiteral("mapAvailable"));
    reported = new QLabel(detail);
    reported->setObjectName(QStringLiteral("mapReported"));
    reported->setWordWrap(true);
    faultCount = new QLabel(detail);
    faultCount->setObjectName(QStringLiteral("mapFaultCount"));
    form->addRow(tr("连接状态"), connection);
    form->addRow(tr("可用格口"), available);
    form->addRow(tr("故障格口"), faultCount);
    form->addRow(tr("最近上报"), reported);
    summary->addLayout(form);
    summary->addStretch();

    auto *enter = new QPushButton(tr("进入柜机"), detail);
    enter->setObjectName(QStringLiteral("enterCabinetButton"));
    enter->setEnabled(selection->current() != nullptr);
    summary->addWidget(enter);
    body->addWidget(detailScroll, 3);
    page->addLayout(body, 1);

    connect(zoomIn, &QPushButton::clicked, map, [map] { map->zoomBy(1.25); });
    connect(zoomOut, &QPushButton::clicked, map, [map] { map->zoomBy(0.8); });
    connect(reset, &QPushButton::clicked, map, &CampusMapView::resetView);
    connect(selection, &CabinetSelection::changed, this, &CampusPage::updateSummary);
    connect(selection, &CabinetSelection::changed, detailScroll, [detailScroll] {
        detailScroll->verticalScrollBar()->setValue(0);
    });
    connect(map, &CampusMapView::enterRequested, enter, &QPushButton::click);
    connect(service, &LockerService::cabinetChanged, this, [this](int index) {
        if (index == this->selection->currentIndex()) {
            updateSummary();
        }
    });
    connect(enter, &QPushButton::clicked, this, &CampusPage::enterCabinetRequested);
    updateSummary();
}

void CampusPage::updateSummary()
{
    const auto *cabinet = selection->current();
    cabinetId->setText(cabinet ? cabinet->id : tr("未选柜机"));
    location->setText(cabinet ? cabinet->location : tr("暂无配置"));
    slotCount->setText(cabinet ? QString::number(cabinet->lockers.size()) : tr("未知"));
    connection->setText(cabinet ? connectionStateText(cabinet->connection) : tr("未知"));
    const auto count = cabinet ? service->availableCount(*cabinet) : std::nullopt;
    const bool offline = cabinet && cabinet->connection == ConnectionState::Offline;
    available->setText(count ? QString::number(*count) : (offline ? tr("不可用") : tr("未知")));
    const QDateTime received = cabinet ? cabinet->receivedAt : QDateTime();
    reported->setText(receivedAtText(received) + (offline && received.isValid() ? tr("（过期）") : QString()));
    const bool healthKnown = cabinet && std::any_of(cabinet->lockers.cbegin(), cabinet->lockers.cend(),
        [](const Locker &locker) { return locker.state.health != LockerHealth::Unknown; });
    if (healthKnown) {
        const auto faults = std::count_if(cabinet->lockers.cbegin(), cabinet->lockers.cend(),
            [](const Locker &locker) { return locker.state.health == LockerHealth::Fault; });
        faultCount->setText(QString::number(faults) + (offline ? tr("（过期）") : QString()));
    } else {
        faultCount->setText(tr("未知"));
    }
}
