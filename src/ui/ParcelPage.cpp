#include "ParcelPage.h"

#include "../services/ParcelService.h"

#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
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
    auto *title = new QLabel(tr("存取件"), surface);
    title->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(title);

    tabs = new QTabWidget(surface);
    tabs->setObjectName(QStringLiteral("parcelTabs"));
    layout->addWidget(tabs, 1);

    auto *depositTab = new QWidget(tabs);
    tabs->addTab(depositTab, tr("存件"));
    auto *depositLayout = new QVBoxLayout(depositTab);
    depositLayout->setContentsMargins(16, 16, 16, 16);
    auto *entry = new QWidget(depositTab);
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
    depositLayout->addWidget(entry);
    result = new QLabel(depositTab);
    result->setObjectName(QStringLiteral("depositResult"));
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setMaximumWidth(475);
    result->setVisible(false);
    depositLayout->addWidget(result);
    depositLayout->addStretch();

    auto *pickupTab = new QWidget(tabs);
    tabs->addTab(pickupTab, tr("取件"));
    auto *pickupLayout = new QVBoxLayout(pickupTab);
    pickupLayout->setContentsMargins(16, 16, 16, 16);
    auto *pickupForm = new QWidget(pickupTab);
    pickupForm->setMaximumWidth(475);
    auto *pickupFields = new QFormLayout(pickupForm);
    pickupFields->setContentsMargins(0, 0, 0, 0);
    pickupCode = new QLineEdit(pickupForm);
    pickupCode->setObjectName(QStringLiteral("pickupCode"));
    pickupCode->setEchoMode(QLineEdit::Password);
    pickupCode->setInputMethodHints(Qt::ImhDigitsOnly);
    pickupCode->setPlaceholderText(tr("请输入六位取件码"));
    auto *pickupButton = new QPushButton(tr("验证并开门"), pickupForm);
    pickupButton->setObjectName(QStringLiteral("pickupSubmit"));
    pickupFields->addRow(tr("取件码"), pickupCode);
    pickupFields->addRow(QString{}, pickupButton);
    pickupLayout->addWidget(pickupForm);
    pickupResult = new QLabel(pickupTab);
    pickupResult->setObjectName(QStringLiteral("pickupResult"));
    pickupResult->setTextFormat(Qt::PlainText);
    pickupResult->setWordWrap(true);
    pickupResult->setMaximumWidth(475);
    pickupResult->hide();
    pickupLayout->addWidget(pickupResult);
    pickupLayout->addStretch();
    connect(pickupButton, &QPushButton::clicked, this, &ParcelPage::submitPickup);
    connect(pickupCode, &QLineEdit::returnPressed, this, &ParcelPage::submitPickup);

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

void ParcelPage::setBusinessEnabled(bool enabled)
{
    tabs->setEnabled(enabled);
}

void ParcelPage::beginForCabinet(const QString &cabinetId)
{
    tabs->setCurrentIndex(0);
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

void ParcelPage::beginPickup()
{
    tabs->setCurrentIndex(1);
    pickupCode->setFocus(Qt::ShortcutFocusReason);
}

void ParcelPage::submitPickup()
{
    pickupLocker.clear();
    const auto outcome = service->startPickup(pickupCode->text());
    pickupCode->clear();
    pickupLocker = outcome.lockerId;
    pickupOperation = outcome.operationId;
    pickupResult->show();
    if (pickupLocker.isEmpty())
        pickupResult->setText(outcome.error);
    else
        refreshResult();
}

void ParcelPage::refreshResult()
{
    if (!currentLocker.isEmpty()) {
        const auto status = service->operationStatus(currentLocker, currentOperation);
        result->setText(tr("包裹 %1 · 格口 %2\n%3").arg(currentParcel, currentLocker,
            status.isEmpty() ? tr("当前操作已结束。") : status));
    }
    if (!pickupLocker.isEmpty()) {
        const auto status = service->operationStatus(pickupLocker, pickupOperation);
        pickupResult->setText(tr("格口 %1\n%2").arg(pickupLocker,
            status.isEmpty() ? tr("当前操作已结束。") : status));
    }
}
