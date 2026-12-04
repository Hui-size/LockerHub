#include "ParcelPage.h"

#include "../services/ParcelService.h"

#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

ParcelPage::ParcelPage(ParcelService *service, QWidget *parent)
    : QWidget(parent), service(service)
{
    auto *surface = new QFrame(this);
    surface->setObjectName(QStringLiteral("workspaceSurface"));
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(0, 0, 0, 0);
    page->addWidget(surface);
    auto *layout = new QVBoxLayout(surface);
    layout->setContentsMargins(32, 32, 32, 32);
    layout->setSpacing(16);
    auto *title = new QLabel(tr("存件"), surface);
    title->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(title);

    auto *entry = new QWidget(surface);
    entry->setMaximumWidth(475);
    auto *form = new QFormLayout(entry);
    form->setContentsMargins(0, 0, 0, 0);
    form->setVerticalSpacing(12);
    number = new QLineEdit(entry);
    number->setObjectName(QStringLiteral("depositNumber"));
    number->setPlaceholderText(tr("例如 DEMO-001"));
    size = new QComboBox(entry);
    size->setObjectName(QStringLiteral("depositSize"));
    for (const auto option : {LockerSize::Small, LockerSize::Medium, LockerSize::Large})
        size->addItem(lockerSizeText(option), static_cast<int>(option));

    target = new QComboBox(entry);
    target->setObjectName(QStringLiteral("depositCabinet"));
    target->addItem(tr("自动选择"), QString{});
    for (const auto &cabinet : service->cabinets())
        target->addItem(QStringLiteral("%1 · %2").arg(cabinet.id, cabinet.location), cabinet.id);

    form->addRow(tr("虚构包裹号"), number);
    form->addRow(tr("包裹规格"), size);
    form->addRow(tr("目标柜机"), target);
    auto *start = new QPushButton(tr("分配格口并开门"), entry);
    start->setObjectName(QStringLiteral("depositSubmit"));
    form->addRow(QString{}, start);
    layout->addWidget(entry);
    result = new QLabel(surface);
    result->setObjectName(QStringLiteral("depositResult"));
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setMaximumWidth(475);
    result->setVisible(false);
    layout->addWidget(result);
    layout->addStretch();

    connect(start, &QPushButton::clicked, this, &ParcelPage::submit);
    connect(number, &QLineEdit::returnPressed, this, &ParcelPage::submit);
    connect(service, &ParcelService::statusChanged, this, &ParcelPage::refreshResult);
    connect(service, &ParcelService::depositCompleted, this,
            [this](const QString &parcelId, const QString &lockerId, const QString &code) {
        auto *dialog = new QMessageBox(QMessageBox::Information, tr("存件成功"),
            tr("包裹 %1 · 格口 %2\n\n取件码  %3\n有效期 72 小时。请在关闭本窗口前记下取件码。")
                .arg(parcelId, lockerId, code),
            QMessageBox::Ok, window());
        dialog->setTextFormat(Qt::PlainText);
        dialog->setObjectName(QStringLiteral("pickupCodeReceipt"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->button(QMessageBox::Ok)->setText(tr("完成"));
        dialog->open();
    });
}

void ParcelPage::beginForCabinet(const QString &cabinetId)
{
    const int index = target->findData(cabinetId);
    target->setCurrentIndex(index < 0 ? 0 : index);
    number->setFocus(Qt::ShortcutFocusReason);
}

void ParcelPage::submit()
{
    currentLocker.clear();
    currentParcel = number->text().trimmed();
    const auto outcome = service->startDeposit(currentParcel, static_cast<LockerSize>(size->currentData().toInt()),
                                                target->currentData().toString());
    currentLocker = outcome.lockerId;
    currentOperation = outcome.operationId;
    result->setVisible(true);
    if (currentLocker.isEmpty()) {
        result->setText(outcome.error);
    } else {
        refreshResult();
        number->clear();
    }
}

void ParcelPage::refreshResult()
{
    if (currentLocker.isEmpty())
        return;

    const auto status = service->depositStatus(currentLocker, currentOperation);
    if (!status.isEmpty())
        result->setText(tr("包裹 %1 · 格口 %2\n%3").arg(currentParcel, currentLocker, status));
}
