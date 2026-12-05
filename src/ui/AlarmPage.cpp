#include "AlarmPage.h"

#include "../services/AlarmService.h"

#include <QComboBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
QString timeText(const QDateTime &value)
{
    return value.isValid() ? value.toLocalTime().toString(QStringLiteral("MM-dd HH:mm:ss")) : QStringLiteral("—");
}
}

AlarmPage::AlarmPage(AlarmService *service, const QList<Cabinet> &cabinets, QWidget *parent)
    : QWidget(parent), service(service), cabinet(new QComboBox(this)), status(new QComboBox(this)),
      type(new QComboBox(this)), table(new QTableWidget(0, 6, this)), summary(new QLabel(this)),
      details(new QLabel(this)), confirm(new QPushButton(tr("确认并备注…"), this)),
      locate(new QPushButton(tr("定位格口"), this))
{
    cabinet->setObjectName(QStringLiteral("alarmCabinet"));
    status->setObjectName(QStringLiteral("alarmStatus"));
    type->setObjectName(QStringLiteral("alarmType"));
    table->setObjectName(QStringLiteral("alarmTable"));
    details->setObjectName(QStringLiteral("alarmDetails"));
    summary->setObjectName(QStringLiteral("alarmSummary"));
    confirm->setObjectName(QStringLiteral("confirmAlarm"));
    locate->setObjectName(QStringLiteral("locateAlarm"));

    cabinet->addItem(tr("全部柜机"), QString{});
    for (const auto &entry : cabinets)
        cabinet->addItem(entry.id, entry.id);
    status->addItem(tr("全部状态"), QString{});
    status->addItem(tr("待确认"), QStringLiteral("ACTIVE"));
    status->addItem(tr("已确认 · 未恢复"), QStringLiteral("CONFIRMED"));
    status->addItem(tr("已恢复"), QStringLiteral("RESOLVED"));
    type->addItem(tr("全部类型"), QString{});
    type->addItem(tr("柜机离线"), QStringLiteral("cabinet_offline"));
    type->addItem(tr("柜门关闭超时／卡门"), QStringLiteral("door_close_timeout"));
    type->addItem(tr("命令超时"), QStringLiteral("command_timeout"));
    type->addItem(tr("状态冲突"), QStringLiteral("state_conflict"));

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(cabinet);
    toolbar->addWidget(status);
    toolbar->addWidget(type);
    toolbar->addStretch();
    toolbar->addWidget(summary);
    table->setHorizontalHeaderLabels({tr("异常"), tr("柜机"), tr("格口"), tr("状态"), tr("最近发生"), tr("恢复时间")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (auto *label : {summary, details}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *footer = new QHBoxLayout;
    footer->addWidget(details, 1);
    footer->addWidget(confirm);
    footer->addWidget(locate);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbar);
    layout->addWidget(table, 1);
    layout->addLayout(footer);

    for (auto *filter : {cabinet, status, type})
        connect(filter, &QComboBox::currentIndexChanged, this, &AlarmPage::reload);
    connect(table, &QTableWidget::itemSelectionChanged, this, &AlarmPage::updateSelection);
    connect(confirm, &QPushButton::clicked, this, &AlarmPage::confirmSelection);
    connect(locate, &QPushButton::clicked, this, [this] {
        if (const auto *entry = selected())
            emit locateRequested(entry->cabinetId, entry->lockerId);
    });
    connect(service, &AlarmService::changed, this, &AlarmPage::reload);
    reload();
}

const AlarmRecord *AlarmPage::selected() const
{
    const auto rows = table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return nullptr;
    return &visibleRecords.at(rows.first().row());
}

void AlarmPage::reload()
{
    const auto *previous = selected();
    const auto previousId = previous ? previous->id : QString{};
    const QSignalBlocker blocker(table);
    table->clearSelection();
    table->setRowCount(0);
    visibleRecords.clear();
    QString error;
    const auto records = service->records(error);
    for (const auto &entry : records) {
        if ((cabinet->currentIndex() && cabinet->currentData().toString() != entry.cabinetId) ||
            (status->currentIndex() && status->currentData().toString() != entry.status) ||
            (type->currentIndex() && type->currentData().toString() != entry.code))
            continue;
        const auto row = table->rowCount();
        visibleRecords.append(entry);
        table->insertRow(row);
        const auto typeIndex = type->findData(entry.code);
        const auto statusIndex = status->findData(entry.status);
        const QStringList values{typeIndex < 0 ? entry.code : type->itemText(typeIndex), entry.cabinetId,
            entry.lockerId.isEmpty() ? QStringLiteral("—") : entry.lockerId,
            statusIndex < 0 ? entry.status : status->itemText(statusIndex), timeText(entry.lastAt), timeText(entry.resolvedAt)};
        for (int col = 0; col < values.size(); ++col)
            table->setItem(row, col, new QTableWidgetItem(values.at(col)));
        if (previousId == entry.id)
            table->selectRow(row);
    }
    summary->setText(!error.isEmpty() ? error : records.isEmpty() ? tr("暂无异常记录。")
        : visibleRecords.isEmpty() ? tr("没有符合筛选条件的异常。") : tr("显示 %1 条").arg(visibleRecords.size()));
    updateSelection();
}

void AlarmPage::updateSelection()
{
    const auto *entry = selected();
    confirm->setEnabled(entry && entry->status == "ACTIVE");
    locate->setEnabled(entry != nullptr);
    locate->setText(entry && entry->lockerId.isEmpty() ? tr("定位柜机") : tr("定位格口"));
    details->setText(entry ? tr("首次发生 %1　确认 %2　恢复 %3\n%4")
        .arg(timeText(entry->firstAt), timeText(entry->confirmedAt), timeText(entry->resolvedAt), entry->note)
        : tr("选择一条异常查看详情。"));
}

void AlarmPage::confirmSelection()
{
    const auto *entry = selected();
    if (!entry || entry->status != "ACTIVE")
        return;
    const auto id = entry->id;
    bool accepted = false;
    const auto note = QInputDialog::getText(this, tr("确认异常"), tr("确认备注（可留空）"),
                                            QLineEdit::Normal, {}, &accepted);
    if (accepted && !service->confirm(id, note.left(500)))
        reload();
}
