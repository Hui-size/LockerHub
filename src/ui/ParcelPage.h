#pragma once

#include <QWidget>

class ParcelService;
class QComboBox;
class QLabel;
class QLineEdit;
class QTabWidget;

class ParcelPage final : public QWidget
{
    Q_OBJECT

public:
    explicit ParcelPage(ParcelService *service, QWidget *parent = nullptr);
    void beginForCabinet(const QString &cabinetId);
    void beginPickup();
    void setBusinessEnabled(bool enabled);

private:
    void submit();
    void submitPickup();
    void refreshResult();

    ParcelService *service;
    QLineEdit *number = nullptr;
    QComboBox *size = nullptr;
    QComboBox *target = nullptr;
    QLabel *result = nullptr;
    QString currentLocker;
    QString currentOperation;
    QString currentParcel;
    QTabWidget *tabs = nullptr;
    QLineEdit *pickupCode = nullptr;
    QLabel *pickupResult = nullptr;
    QString pickupLocker;
    QString pickupOperation;
};
