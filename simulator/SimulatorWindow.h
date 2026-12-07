#pragma once

#include "SnapshotStore.h"

#include <QMainWindow>

class CabinetSession;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

class SimulatorWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit SimulatorWindow(const QString &snapshotPath);

private:
    void buildUi();
    void updateControls();
    void showCabinet();
    void refreshLockerRow(int cabinetIndex, int row);
    void showLocker();
    void applyState();
    void applyParcelAction(ParcelAction action);
    void resetState();
    void log(const QString &text);

    SnapshotStore store;
    QList<CabinetSession *> devices;
    QComboBox *cabinet = nullptr;
    QTableWidget *table = nullptr;
    QLineEdit *host = nullptr;
    QSpinBox *port = nullptr;
    QLabel *connection = nullptr;
    QLabel *notice = nullptr;
    QLabel *doorTimeoutNotice = nullptr;
    QPushButton *toggle = nullptr;
    QPushButton *connectAll = nullptr;
    QPushButton *disconnectAll = nullptr;
    QPushButton *apply = nullptr;
    QPushButton *reset = nullptr;
    QPushButton *putParcel = nullptr;
    QPushButton *takeParcel = nullptr;
    QPushButton *closeDepositDoor = nullptr;
    QPushButton *repeatFrame = nullptr;
    QPushButton *invalidJson = nullptr;
    QPushButton *dropConnection = nullptr;
    QCheckBox *testMode = nullptr;
    QCheckBox *pauseHeartbeat = nullptr;
    QCheckBox *shortDoorTimeout = nullptr;
    QCheckBox *jamDoor = nullptr;
    QComboBox *door = nullptr;
    QComboBox *occupancy = nullptr;
    QComboBox *health = nullptr;
    QComboBox *ackFault = nullptr;
    QPlainTextEdit *activity = nullptr;
};
