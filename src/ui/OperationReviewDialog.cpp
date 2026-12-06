#include "OperationReviewDialog.h"

#include "../services/OperationReviewService.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

OperationReviewDialog::OperationReviewDialog(OperationReviewService *service, QWidget *parent)
    : QDialog(parent), service(service), table(new QTableWidget(0, 4, this)),
      detail(new QLabel(this)), result(new QLabel(this)), reason(new QLineEdit(this)),
      refresh(new QPushButton(tr("获取最新快照"), this)), keep(new QPushButton(tr("保留待核对"), this)),
      succeed(new QPushButton(tr("确认成功"), this)), fail(new QPushButton(tr("确认失败"), this)),
      unlock(new QPushButton(tr("手动解除维护锁定…"), this))
{
    setWindowTitle(tr("核对不确定操作"));
    setObjectName(QStringLiteral("operationReviewDialog"));
    resize(750, 450);
    table->setObjectName(QStringLiteral("uncertainOperations"));
    detail->setObjectName(QStringLiteral("reviewEvidence"));
    reason->setObjectName(QStringLiteral("reviewReason"));
    refresh->setObjectName(QStringLiteral("requestReviewSnapshot"));
    keep->setObjectName(QStringLiteral("keepReview"));
    succeed->setObjectName(QStringLiteral("completeReview"));
    fail->setObjectName(QStringLiteral("failReview"));
    unlock->setObjectName(QStringLiteral("unlockMaintenance"));
    table->setHorizontalHeaderLabels({tr("类型"), tr("格口"), tr("包裹编号"), tr("进入待核对时间")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (auto *label : {detail, result}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    reason->setMaxLength(500);
    reason->setPlaceholderText(tr("填写核对理由，勿输入取件码"));
    reason->setAccessibleName(tr("核对理由"));

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(refresh);
    buttons->addStretch();
    for (auto *button : {keep, succeed, fail})
        buttons->addWidget(button);
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close, this);
    close->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    close->addButton(unlock, QDialogButtonBox::ActionRole);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(table, 1);
    layout->addWidget(detail);
    layout->addWidget(reason);
    layout->addLayout(buttons);
    layout->addWidget(result);
    layout->addWidget(close);

    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(service, &OperationReviewService::changed, this, &OperationReviewDialog::reload);
    connect(table, &QTableWidget::itemSelectionChanged, this, [this] {
        reason->clear();
        result->clear();
        updateSelection();
    });
    connect(reason, &QLineEdit::textChanged, this, &OperationReviewDialog::updateSelection);
    connect(refresh, &QPushButton::clicked, this, [this] {
        const auto *row = selected();
        if (!row)
            return;
        const auto cabinet = row->cabinet;
        QString error;
        if (this->service->requestSnapshot(cabinet, error))
            result->clear();
        else
            result->setText(error);
    });
    connect(keep, &QPushButton::clicked, this, [this] { apply(ReviewDecision::Keep); });
    connect(succeed, &QPushButton::clicked, this, [this] { apply(ReviewDecision::Succeed); });
    connect(fail, &QPushButton::clicked, this, [this] { apply(ReviewDecision::Fail); });
    connect(unlock, &QPushButton::clicked, this, &OperationReviewDialog::unlockMaintenance);
    reload();
}

const UncertainOperation *OperationReviewDialog::selected() const
{
    const auto selection = table->selectionModel()->selectedRows();
    return selection.isEmpty() ? nullptr : &rows.at(selection.first().row());
}

void OperationReviewDialog::reload()
{
    const auto previous = selected() ? selected()->id : QString{};
    const QSignalBlocker blocker(table);
    table->clearSelection();
    table->setRowCount(0);
    rows.clear();
    QString error;
    if (!service->records(rows, error))
        result->setText(error);
    int selectedRow = -1;
    for (const auto &row : rows) {
        const auto index = table->rowCount();
        table->insertRow(index);
        const auto kind = row.kind == "DEPOSIT" ? tr("存件") : row.kind == "PICKUP" ? tr("取件") : tr("维护");
        const QStringList values{kind, row.locker, row.parcel,
            row.updatedAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))};
        for (int col = 0; col < values.size(); ++col)
            table->setItem(index, col, new QTableWidgetItem(values.at(col)));
        if (row.id == previous)
            selectedRow = index;
    }
    if (selectedRow >= 0)
        table->selectRow(selectedRow);
    updateSelection();
}

void OperationReviewDialog::updateSelection()
{
    const auto *row = selected();
    ReviewDecision decision = ReviewDecision::Keep;
    QString facts;
    const bool ready = row && service->evidence(*row, decision, facts);
    refresh->setEnabled(row);
    reason->setEnabled(row);
    const bool canDecide = ready && !reason->text().trimmed().isEmpty();
    keep->setEnabled(canDecide);
    succeed->setEnabled(canDecide && decision == ReviewDecision::Succeed);
    fail->setEnabled(canDecide && decision == ReviewDecision::Fail);
    const bool maintenance = row && row->kind == "MAINTENANCE" && row->parcel.isEmpty();
    QString unlockEvidence;
    unlock->setVisible(maintenance);
    unlock->setEnabled(maintenance && service->canUnlockMaintenance(*row, unlockEvidence) &&
                       !reason->text().trimmed().isEmpty());
    if (maintenance && !unlockEvidence.isEmpty())
        facts += '\n' + unlockEvidence;
    detail->setText(row ? tr("原操作：%1\n原待核对原因：%2\n%3").arg(row->id, row->error, facts)
                        : rows.isEmpty() ? tr("当前没有待核对操作。") : tr("选择一条操作查看设备证据。"));
}

void OperationReviewDialog::unlockMaintenance()
{
    const auto *row = selected();
    if (!row)
        return;
    const auto entry = *row;
    const auto justification = reason->text().trimmed();
    QString evidence;
    if (!service->canUnlockMaintenance(entry, evidence)) {
        result->setText(evidence);
        return;
    }
    QMessageBox dialog(QMessageBox::Question, tr("手动解除维护锁定"),
        tr("%1\n\n请确认格口 %2 的柜门已关闭且格口内没有包裹。确认后结束原维护操作并写入审计。")
            .arg(evidence, entry.locker), QMessageBox::Yes | QMessageBox::Cancel, this);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setDefaultButton(QMessageBox::Cancel);
    dialog.button(QMessageBox::Yes)->setText(tr("已确认，解除锁定"));
    dialog.button(QMessageBox::Cancel)->setText(tr("取消"));
    if (dialog.exec() != QMessageBox::Yes)
        return;
    QString error;
    if (!service->unlockMaintenance(entry, justification, error)) {
        result->setText(error);
        return;
    }
    reason->clear();
    result->setText(tr("维护锁定已解除，处理理由已写入审计。"));
}

void OperationReviewDialog::apply(ReviewDecision decision)
{
    const auto *row = selected();
    if (!row)
        return;
    const auto entry = *row;
    DepositReceipt receipt;
    QString error;
    if (!service->apply(entry, decision, reason->text(), receipt, error)) {
        result->setText(error);
        return;
    }
    reason->clear();
    result->setText(decision == ReviewDecision::Keep ? tr("已记录理由，格口继续保留。") : tr("已完成核对并写入审计。"));
    if (!receipt.code.isEmpty()) {
        QMessageBox message(QMessageBox::Information, tr("存件核对成功"),
            tr("包裹 %1 的取件码为 %2，有效期 72 小时。").arg(receipt.parcelId, receipt.code),
            QMessageBox::Ok, this);
        message.setTextFormat(Qt::PlainText);
        message.exec();
    }
}
