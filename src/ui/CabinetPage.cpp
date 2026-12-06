#include "CabinetPage.h"
#include "CabinetSelection.h"
#include "DoorPreviewDialog.h"
#include "../database/LockerRepository.h"
#include "../models/LockerTableModel.h"
#include "../services/LockerService.h"
#include "../services/CommandTracker.h"
#include "../widgets/CabinetView.h"

#include <QFormLayout>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTableView>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QScrollBar>

namespace {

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
    const QPair<QString, QString> statuses[]{
        {QStringLiteral("#0F766E"), occupancyStateText(OccupancyState::Empty)},
        {QStringLiteral("#D97706"), occupancyStateText(OccupancyState::Occupied)},
        {QStringLiteral("#DC2626"), lockerHealthText(LockerHealth::Fault)},
        {QStringLiteral("#94A3B8"), occupancyStateText(OccupancyState::Unknown)}
    };
    for (const auto &[color, text] : statuses) {
        const QString marker = QStringLiteral(
            "<span style='color:%1;'>●</span> %2").arg(color, text);
        auto *label = new QLabel(marker, legend);
        label->setTextFormat(Qt::RichText);
        layout->addWidget(label);
    }
    return legend;
}

} // namespace

CabinetPage::CabinetPage(CabinetSelection *selection, LockerService *service,
                         LockerRepository *repository, CommandTracker *commands, QWidget *parent)
    : QWidget(parent), selection(selection), tableModel(new LockerTableModel(service, this)),
      repository(repository), commands(commands)
{
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(16);

    auto *header = new QHBoxLayout;
    header->setSpacing(16);
    title = namedLabel({}, QStringLiteral("cabinetTitle"), this);
    title->setWordWrap(true);
    header->addWidget(title, 1);
    connection = namedLabel({}, QStringLiteral("previewBadge"), this);
    header->addWidget(connection);
    chooser = new QComboBox(this);
    chooser->setObjectName(QStringLiteral("cabinetChooser"));
    chooser->setAccessibleName(tr("切换柜机"));
    chooser->setToolTip(tr("切换柜机"));
    for (const auto &cabinet : selection->cabinets()) {
        chooser->addItem(cabinet.id);
    }
    header->addWidget(chooser);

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
    page->addWidget(createLegend(this));

    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    view = new CabinetView(this);
    view->setParcelActionsEnabled(repository != nullptr);
    body->addWidget(view, 7);

    auto *detailPanel = new QFrame(this);
    detailPanel->setObjectName(QStringLiteral("cabinetDetailPanel"));
    auto *detailScroll = new QScrollArea(this);
    detailScroll->setObjectName(QStringLiteral("lockerDetailScroll"));
    detailScroll->setAccessibleName(tr("格口详情"));
    detailScroll->setFrameShape(QFrame::NoFrame);
    detailScroll->setWidgetResizable(true);
    detailScroll->setMinimumWidth(270);
    detailScroll->setWidget(detailPanel);
    body->addWidget(detailScroll, 3);
    connect(selection, &CabinetSelection::changed, detailScroll, [detailScroll] {
        detailScroll->verticalScrollBar()->setValue(0);
    });
    page->addLayout(body, 1);

    auto *panel = new QVBoxLayout(detailPanel);
    panel->setContentsMargins(16, 14, 16, 14);
    panel->setSpacing(10);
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
    auto *showTable = new QPushButton(tr("查看格口列表"), detailPanel);
    showTable->setObjectName(QStringLiteral("showLockerList"));
    panel->addWidget(showTable);

    connect(showTable, &QPushButton::clicked, this, &CabinetPage::showLockerTable);
    connect(commands, &CommandTracker::changed, this, &CabinetPage::refreshMaintenance);
    connect(view, &CabinetView::doorSelected, this, &CabinetPage::showDetails);
    connect(view, &CabinetView::depositRequested, this, &CabinetPage::depositRequested);
    connect(view, &CabinetView::pickupRequested, this, &CabinetPage::pickupRequested);
    connect(chooser, &QComboBox::currentIndexChanged, selection, &CabinetSelection::select);
    connect(selection, &CabinetSelection::changed, this, &CabinetPage::updateCabinet);
    connect(service, &LockerService::lockerChanged, this, [this](int index, int row) {
        if (index == this->selection->currentIndex()) {
            view->updateLocker(*this->selection->current(), row);
            if (selectedLocker == row + 1) {
                showDetails(selectedLocker);
            }
        }
    });
    connect(service, &LockerService::cabinetChanged, this, [this](int index) {
        if (index == this->selection->currentIndex()) {
            const auto &cabinet = *this->selection->current();
            const QString status = connectionStateText(cabinet.connection);
            const bool connectionChanged = connection->text() != status;
            connection->setText(status);
            view->updateConnection(cabinet);
            if (connectionChanged && selectedLocker > 0) {
                showDetails(selectedLocker);
            } else {
                refreshMaintenance();
            }
        }
    });
    updateCabinet();
}

void CabinetPage::updateCabinet()
{
    const auto *cabinet = selection->current();
    const QSignalBlocker blocker(chooser);
    chooser->setCurrentIndex(selection->currentIndex());
    tableModel->setCabinetIndex(selection->currentIndex());
    title->setText(cabinet ? QStringLiteral("%1 · %2").arg(cabinet->id, cabinet->location)
                           : tr("无柜机配置"));
    view->setVisible(cabinet != nullptr);
    connection->setText(cabinet ? connectionStateText(cabinet->connection) : tr("未知"));
    if (cabinet) {
        view->setCabinet(*cabinet);
    }
    selectedLocker = 0;
    details->setCurrentIndex(0);
}

QWidget *CabinetPage::createDetails(QWidget *parent)
{
    auto *content = new QWidget(parent);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    lockerId = namedLabel({}, QStringLiteral("detailLockerId"), content);
    layout->addWidget(lockerId);

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(7);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    sizeValue = namedLabel({}, QStringLiteral("detailSize"), content);
    occupancyValue = namedLabel({}, QStringLiteral("detailOccupancy"), content);
    doorValue = namedLabel({}, QStringLiteral("detailDoor"), content);
    healthValue = namedLabel({}, QStringLiteral("detailHealth"), content);
    reportedValue = namedLabel({}, QStringLiteral("detailReported"), content);
    reportedValue->setWordWrap(true);
    historyValue = namedLabel({}, QStringLiteral("detailHistory"), content);
    historyValue->setWordWrap(true);
    form->addRow(tr("规格"), sizeValue);
    form->addRow(tr("占用状态"), occupancyValue);
    form->addRow(tr("柜门状态"), doorValue);
    form->addRow(tr("设备健康"), healthValue);
    form->addRow(tr("最近上报"), reportedValue);
    form->addRow(tr("历史缓存"), historyValue);
    maintenanceStatus = namedLabel({}, QStringLiteral("maintenanceStatus"), content);
    maintenanceStatus->setTextFormat(Qt::PlainText);
    maintenanceStatus->setWordWrap(true);
    form->addRow(tr("维护状态"), maintenanceStatus);
    layout->addLayout(form);
    auto *buttons = new QHBoxLayout;
    maintenanceOpen = new QPushButton(tr("维护开门"), content);
    maintenanceOpen->setObjectName(QStringLiteral("maintenanceOpen"));
    maintenanceClose = new QPushButton(tr("维护关门"), content);
    maintenanceClose->setObjectName(QStringLiteral("maintenanceClose"));
    buttons->addWidget(maintenanceOpen);
    buttons->addWidget(maintenanceClose);
    layout->addLayout(buttons);
    connect(maintenanceOpen, &QPushButton::clicked, this, [this] { confirmMaintenance(DoorState::Open); });
    connect(maintenanceClose, &QPushButton::clicked, this, [this] { confirmMaintenance(DoorState::Closed); });
    refreshMaintenance();
    layout->addStretch();
    return content;
}

void CabinetPage::locateLocker(const QString &id)
{
    if (const auto *cabinet = selection->current()) {
        for (int index = 0; index < cabinet->lockers.size(); ++index) {
            if (cabinet->lockers.at(index).id == id) {
                view->selectDoor(index);
                return;
            }
        }
    }
}

void CabinetPage::showDetails(int number)
{
    const auto *cabinet = selection->current();
    if (!cabinet || number < 1 || number > cabinet->lockers.size()) {
        return;
    }
    selectedLocker = number;
    const auto &locker = cabinet->lockers.at(number - 1);
    const QString stale = cabinet->connection == ConnectionState::Offline && locker.receivedAt.isValid()
        ? tr("（过期）") : QString();
    lockerId->setText(locker.id);
    sizeValue->setText(lockerSizeText(locker.size));
    occupancyValue->setText(occupancyStateText(locker.state.occupancy) + stale);
    doorValue->setText(doorStateText(locker.state.door) + stale);
    healthValue->setText(lockerHealthText(locker.state.health) + stale);
    reportedValue->setText(receivedAtText(locker.receivedAt) + stale);
    QString history = tr("暂无缓存");
    if (locker.receivedAt.isValid()) {
        history = tr("见最近上报");
    } else if (!repository) {
        history = tr("数据库不可用");
    } else {
        std::optional<CachedLocker> cached;
        if (!repository->readLockerCache(locker.id, cached)) {
            history = tr("读取失败");
            historyValue->setToolTip(repository->errorText());
        } else if (cached) {
            history = tr("%1（过期）\n%2 / %3 / %4").arg(receivedAtText(cached->receivedAt),
                doorStateText(cached->state.door), occupancyStateText(cached->state.occupancy),
                lockerHealthText(cached->state.health));
        }
    }
    if (history != tr("读取失败")) {
        historyValue->setToolTip({});
    }
    historyValue->setText(history);
    details->setCurrentIndex(1);
    refreshMaintenance();
}

void CabinetPage::refreshMaintenance()
{
    const auto *cabinet = selection->current();
    const bool selected = cabinet && selectedLocker > 0 && selectedLocker <= cabinet->lockers.size();
    const auto id = selected ? cabinet->lockers.at(selectedLocker - 1).id : QString{};
    const auto cabinetId = selected ? cabinet->id : QString{};
    maintenanceOpen->setEnabled(selected && commands->canSend(cabinetId, id, DoorState::Open));
    maintenanceClose->setEnabled(selected && commands->canSend(cabinetId, id, DoorState::Closed));
    const auto status = selected ? commands->status(id) : QString{};
    maintenanceStatus->setText(status.isEmpty() ? tr("暂无维护命令") : status);
}

void CabinetPage::confirmMaintenance(DoorState target)
{
    const auto *cabinet = selection->current();
    if (!cabinet || selectedLocker < 1 || selectedLocker > cabinet->lockers.size())
        return;

    const auto cabinetId = cabinet->id;
    const auto id = cabinet->lockers.at(selectedLocker - 1).id;
    if (!commands->canSend(cabinetId, id, target))
        return;

    const auto action = target == DoorState::Open ? tr("开启") : tr("关闭");
    QMessageBox confirm(QMessageBox::Question, tr("确认柜门维护"),
        tr("确认%1模拟格口 %2 的柜门？").arg(action, id),
        QMessageBox::Yes | QMessageBox::No, this);
    confirm.button(QMessageBox::Yes)->setText(tr("确认"));
    confirm.button(QMessageBox::No)->setText(tr("取消"));
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes)
        return;

    commands->requestDoor(cabinetId, id, target);
    refreshMaintenance();
}

void CabinetPage::showLockerTable()
{
    auto *dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("lockerListDialog"));
    dialog->setWindowTitle(tr("格口状态列表"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->resize(760, 435);

    auto *layout = new QVBoxLayout(dialog);
    auto *table = new QTableView(dialog);
    table->setObjectName(QStringLiteral("lockerTable"));
    table->setModel(tableModel);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog->show();
}
