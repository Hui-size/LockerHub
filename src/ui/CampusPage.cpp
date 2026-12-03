#include "CampusPage.h"
#include "CabinetSelection.h"
#include "../widgets/CampusMapView.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

CampusPage::CampusPage(CabinetSelection *selection, QWidget *parent)
    : QWidget(parent), selection(selection)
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
    auto *map = new CampusMapView(selection, mapPanel);
    mapLayout->addWidget(map, 1);
    auto *legend = new QLabel(tr("● 状态未知   ·   选择图钉查看柜机"), mapPanel);
    legend->setObjectName(QStringLiteral("campusLegend"));
    mapLayout->addWidget(legend);
    body->addWidget(mapPanel, 7);

    auto *detail = new QFrame(this);
    detail->setObjectName(QStringLiteral("cabinetDetailPanel"));
    detail->setMinimumWidth(250);
    auto *summary = new QVBoxLayout(detail);
    summary->setContentsMargins(24, 24, 24, 24);
    summary->setSpacing(16);
    auto *summaryTitle = new QLabel(tr("柜机状态"), detail);
    summaryTitle->setObjectName(QStringLiteral("detailTitle"));
    summary->addWidget(summaryTitle);

    cabinetId = new QLabel(detail);
    cabinetId->setObjectName(QStringLiteral("mapCabinetId"));
    summary->addWidget(cabinetId);
    location = new QLabel(detail);
    location->setObjectName(QStringLiteral("mapCabinetLocation"));
    summary->addWidget(location);

    auto *form = new QFormLayout;
    form->setSpacing(12);
    slotCount = new QLabel(detail);
    slotCount->setObjectName(QStringLiteral("mapLockerCount"));
    form->addRow(tr("格口数量"), slotCount);
    form->addRow(tr("连接状态"), new QLabel(tr("未知"), detail));
    form->addRow(tr("可用格口"), new QLabel(tr("未知"), detail));
    form->addRow(tr("最近上报"), new QLabel(tr("暂无上报"), detail));
    form->addRow(tr("告警"), new QLabel(tr("未知"), detail));
    summary->addLayout(form);
    summary->addStretch();

    auto *enter = new QPushButton(tr("进入柜机"), detail);
    enter->setObjectName(QStringLiteral("enterCabinetButton"));
    enter->setEnabled(selection->current() != nullptr);
    summary->addWidget(enter);
    body->addWidget(detail, 3);
    page->addLayout(body, 1);

    connect(zoomIn, &QPushButton::clicked, map, [map] { map->zoomBy(1.25); });
    connect(zoomOut, &QPushButton::clicked, map, [map] { map->zoomBy(0.8); });
    connect(reset, &QPushButton::clicked, map, &CampusMapView::resetView);
    connect(selection, &CabinetSelection::changed, this, &CampusPage::updateSummary);
    connect(enter, &QPushButton::clicked, this, &CampusPage::enterCabinetRequested);
    updateSummary();
}

void CampusPage::updateSummary()
{
    const auto *cabinet = selection->current();
    cabinetId->setText(cabinet ? cabinet->id : tr("未选柜机"));
    location->setText(cabinet ? cabinet->location : tr("暂无配置"));
    slotCount->setText(cabinet ? QString::number(cabinet->lockerCount) : tr("未知"));
}
