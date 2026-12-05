#include "ParcelReviewDialog.h"

#include "../services/CommandTracker.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

ParcelReviewDialog::ParcelReviewDialog(LockerRepository *repository, CommandTracker *commands, QWidget *parent)
    : QDialog(parent), repository(repository), commands(commands),
      table(new QTableWidget(0, 3, this)), discard(new QPushButton(tr("移除所选包裹…"), this)),
      hint(new QLabel(this)), result(new QLabel(this))
{
    setObjectName(QStringLiteral("parcelReviewDialog"));
    setWindowTitle(tr("处理待核对包裹"));
    resize(590, 350);
    table->setObjectName(QStringLiteral("parcelReviewTable"));
    table->setHorizontalHeaderLabels({tr("包裹编号"), tr("柜机"), tr("格口")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    discard->setObjectName(QStringLiteral("discardReviewParcel"));
    for (auto *label : {hint, result}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    buttons->addButton(discard, QDialogButtonBox::DestructiveRole);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(table);
    layout->addWidget(hint);
    layout->addWidget(result);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(discard, &QPushButton::clicked, this, &ParcelReviewDialog::discardSelected);
    connect(table, &QTableWidget::itemSelectionChanged, this, &ParcelReviewDialog::refreshSelection);
    reload();
}

void ParcelReviewDialog::reload()
{
    const QSignalBlocker blocker(table);
    if (!repository->readParcelsForReview(entries)) {
        result->setText(tr("无法读取待核对包裹：%1").arg(repository->errorText()));
        entries.clear();
    }
    table->clearContents();
    table->setRowCount(entries.size());
    for (int row = 0; row < table->rowCount(); ++row) {
        const auto &entry = entries.at(row);
        table->setItem(row, 0, new QTableWidgetItem(entry.parcelId));
        table->setItem(row, 1, new QTableWidgetItem(entry.cabinetId));
        table->setItem(row, 2, new QTableWidgetItem(entry.lockerId));
    }
    table->clearSelection();
    refreshSelection();
}

void ParcelReviewDialog::refreshSelection()
{
    discard->setEnabled(table->selectionModel()->hasSelection());
    hint->setText(entries.isEmpty() ? tr("当前没有待核对包裹。")
        : tr("移除包裹后，模拟器会清空并关闭对应格口。离线时会在重连后处理。"));
}

void ParcelReviewDialog::discardSelected()
{
    const auto selection = table->selectionModel()->selectedRows();
    if (selection.isEmpty())
        return;
    const auto entry = entries.at(selection.first().row());
    QMessageBox confirmation(QMessageBox::Question, tr("确认移除待核对包裹"),
        tr("移除包裹 %2 并清空模拟格口 %1？此操作会作废原取件码。")
            .arg(entry.lockerId, entry.parcelId),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::Cancel);
    confirmation.button(QMessageBox::Yes)->setText(tr("确认移除"));
    confirmation.button(QMessageBox::Cancel)->setText(tr("取消"));
    if (confirmation.exec() != QMessageBox::Yes)
        return;
    QString operationId;
    if (!repository->discardReviewParcel(entry, QDateTime::currentDateTimeUtc(), operationId)) {
        result->setText(tr("移除失败：%1").arg(repository->errorText()));
        return;
    }
    commands->reviewCleared(entry.lockerId, operationId);
    result->setText(tr("已移除包裹 %1，并安排清空格口 %2。").arg(entry.parcelId, entry.lockerId));
    reload();
}
