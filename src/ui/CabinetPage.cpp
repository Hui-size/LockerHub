#include "CabinetPage.h"
#include "CabinetSelection.h"
#include "DoorPreviewDialog.h"
#include "../widgets/CabinetView.h"

#include <QFormLayout>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

constexpr PreviewLockers Lockers{{
    {1, PreviewSize::Small, PreviewStatus::Available},
    {2, PreviewSize::Small, PreviewStatus::Occupied},
    {3, PreviewSize::Medium, PreviewStatus::Available},
    {4, PreviewSize::Large, PreviewStatus::Unknown},
    {5, PreviewSize::Small, PreviewStatus::Occupied},
    {6, PreviewSize::Small, PreviewStatus::Available},
    {7, PreviewSize::Medium, PreviewStatus::Fault},
    {8, PreviewSize::Large, PreviewStatus::Available},
    {9, PreviewSize::Small, PreviewStatus::Available},
    {10, PreviewSize::Medium, PreviewStatus::Occupied},
    {11, PreviewSize::Medium, PreviewStatus::Available},
    {12, PreviewSize::Large, PreviewStatus::Unknown}
}};

QLabel *namedLabel(const QString &text, const QString &name, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(name);
    return label;
}

QWidget *createLegend(QWidget *parent)
{
    auto *legend = new QWidget(parent);
    auto *layout = new QHBoxLayout(legend);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    const PreviewStatus statuses[]{PreviewStatus::Available, PreviewStatus::Occupied,
                                   PreviewStatus::Fault, PreviewStatus::Unknown};
    for (auto status : statuses) {
        const QString marker = QStringLiteral(
            "<span style='color:%1;'>●</span> %2").arg(previewStatusColor(status).name(),
                                                       previewStatusText(status));
        auto *label = new QLabel(marker, legend);
        label->setTextFormat(Qt::RichText);
        layout->addWidget(label);
    }
    return legend;
}

} // namespace

CabinetPage::CabinetPage(CabinetSelection *selection, QWidget *parent)
    : QWidget(parent), selection(selection)
{
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(16);

    auto *header = new QHBoxLayout;
    header->setSpacing(16);
    title = namedLabel({}, QStringLiteral("cabinetTitle"), this);
    header->addWidget(title);
    header->addWidget(namedLabel(tr("UI 测试数据"), QStringLiteral("previewBadge"), this));
    chooser = new QComboBox(this);
    chooser->setObjectName(QStringLiteral("cabinetChooser"));
    chooser->setAccessibleName(tr("切换柜机"));
    chooser->setToolTip(tr("切换预览柜机"));
    for (const auto &cabinet : selection->cabinets()) {
        chooser->addItem(cabinet.id);
    }
    header->addWidget(chooser);
    header->addStretch();
    header->addWidget(createLegend(this));
    auto *preview = new QPushButton(tr("动画组件预览…"), this);
    preview->setObjectName(QStringLiteral("doorPreviewButton"));
    header->addWidget(preview);
    connect(preview, &QPushButton::clicked, this, [this] {
        auto *dialog = new DoorPreviewDialog(this);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    });
    page->addLayout(header);

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    view = new CabinetView(Lockers, this);
    body->addWidget(view, 7);

    auto *detailPanel = new QFrame(this);
    detailPanel->setObjectName(QStringLiteral("cabinetDetailPanel"));
    detailPanel->setMinimumWidth(250);
    body->addWidget(detailPanel, 3);
    page->addLayout(body, 1);

    auto *panel = new QVBoxLayout(detailPanel);
    panel->setContentsMargins(24, 24, 24, 24);
    panel->setSpacing(16);
    panel->addWidget(namedLabel(tr("格口详情"), QStringLiteral("detailTitle"), detailPanel));

    details = new QStackedWidget(detailPanel);
    details->setObjectName(QStringLiteral("cabinetDetails"));
    panel->addWidget(details, 1);

    auto *hint = new QLabel(tr("请选择一个柜门查看详情。也可按 Tab 进入柜机，用方向键移动，再按回车或空格确认。"), details);
    hint->setObjectName(QStringLiteral("detailHint"));
    hint->setWordWrap(true);
    hint->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    details->addWidget(hint);
    details->addWidget(createDetails(details));

    connect(view, &CabinetView::doorSelected, this, &CabinetPage::showDetails);
    connect(chooser, &QComboBox::currentIndexChanged, selection, &CabinetSelection::select);
    connect(selection, &CabinetSelection::changed, this, &CabinetPage::updateCabinet);
    updateCabinet();
}

void CabinetPage::updateCabinet()
{
    const auto *cabinet = selection->current();
    const QSignalBlocker blocker(chooser);
    chooser->setCurrentIndex(selection->currentIndex());
    title->setText(cabinet ? QStringLiteral("%1 · %2").arg(cabinet->id, cabinet->location)
                           : tr("无柜机配置"));
    view->setVisible(cabinet != nullptr);
    if (cabinet) {
        view->setCabinetId(cabinet->id);
    }
    details->setCurrentIndex(0);
}

QWidget *CabinetPage::createDetails(QWidget *parent)
{
    auto *content = new QWidget(parent);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);

    lockerId = namedLabel({}, QStringLiteral("detailLockerId"), content);
    layout->addWidget(lockerId);

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(24);
    form->setVerticalSpacing(12);
    sizeValue = namedLabel({}, QStringLiteral("detailSize"), content);
    occupancyValue = namedLabel({}, QStringLiteral("detailOccupancy"), content);
    doorValue = namedLabel({}, QStringLiteral("detailDoor"), content);
    healthValue = namedLabel({}, QStringLiteral("detailHealth"), content);
    form->addRow(tr("规格"), sizeValue);
    form->addRow(tr("占用状态"), occupancyValue);
    form->addRow(tr("柜门状态"), doorValue);
    form->addRow(tr("设备健康"), healthValue);
    form->addRow(tr("最近上报"), new QLabel(tr("未接入"), content));
    form->addRow(tr("当前包裹"), new QLabel(tr("无业务记录"), content));
    form->addRow(tr("当前操作"), new QLabel(tr("无操作"), content));
    layout->addLayout(form);
    layout->addStretch();
    return content;
}

void CabinetPage::showDetails(int number)
{
    const auto &locker = Lockers.at(number - 1);
    const bool normal = locker.status == PreviewStatus::Available
        || locker.status == PreviewStatus::Occupied;
    lockerId->setText(previewLockerId(number, selection->current()->id));
    sizeValue->setText(previewSizeText(locker.size));
    occupancyValue->setText(normal ? previewStatusText(locker.status) : tr("未知"));
    doorValue->setText(normal ? tr("关闭") : tr("未知"));
    healthValue->setText(normal ? tr("正常") : previewStatusText(locker.status));
    details->setCurrentIndex(1);
}
