#include "SimulatorWindow.h"

#include "CabinetSession.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {
QString endpoint(const QString &text)
{
    const auto address = text.trimmed();
    return address.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("127.0.0.1") : address;
}
}

SimulatorWindow::SimulatorWindow(const QString &snapshotPath)
    : store(snapshotPath)
{
    buildUi();
    for (const auto &item : store.cabinets()) {
        auto *device = new CabinetSession(item.id, item.name, this);
        device->setLockers(item.lockers);
        const int index = devices.size();
        device->setExpiryWriter([this, index](int locker, bool jammed, QString &error) {
            return store.expireDoor(index, locker, jammed, error);
        });
        device->setDoorWriter([this, index](int locker, const QString &doorValue,
                                            const QString &request, const QString &purpose, QString &error) {
            return store.saveCommandDoor(index, locker, doorValue, request, purpose, error);
        });
        connect(device, &CabinetSession::lockerChanged, this, [this, index](int row) {
            if (cabinet->currentIndex() != index)
                return;
            refreshLockerRow(index, row);
            if (table->currentRow() == row)
                showLocker();
        });
        devices.append(device);
        cabinet->addItem(QStringLiteral("%1 · %2").arg(item.id, item.name));
        connect(device, &CabinetSession::statusChanged, this, &SimulatorWindow::updateControls);
        connect(device, &CabinetSession::activity, this, &SimulatorWindow::log);
    }

    connect(cabinet, &QComboBox::currentIndexChanged, this, &SimulatorWindow::showCabinet);
    connect(table, &QTableWidget::currentCellChanged, this, &SimulatorWindow::showLocker);
    connect(host, &QLineEdit::textChanged, this, [this] {
        if (!QHostAddress(endpoint(host->text())).isLoopback())
            testMode->setChecked(false);
        updateControls();
    });
    connect(toggle, &QPushButton::clicked, this, [this] {
        auto *device = devices.at(cabinet->currentIndex());
        if (device->isRequested())
            device->stop();
        else
            device->start(endpoint(host->text()), static_cast<quint16>(port->value()));
    });
    connect(connectAll, &QPushButton::clicked, this, [this] {
        for (auto *device : devices)
            device->start(endpoint(host->text()), static_cast<quint16>(port->value()));
    });
    connect(disconnectAll, &QPushButton::clicked, this, [this] {
        for (auto *device : devices)
            device->stop();
    });
    connect(testMode, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled && !QHostAddress(endpoint(host->text())).isLoopback()) {
            testMode->setChecked(false);
            return;
        }
        for (auto *device : devices)
            device->setTestMode(enabled);
        if (!enabled) {
            const QSignalBlocker blocker(shortDoorTimeout);
            shortDoorTimeout->setChecked(false);
        }
        updateControls();
    });
    connect(ackFault, &QComboBox::currentIndexChanged, this, [this](int choice) {
        if (cabinet->currentIndex() >= 0)
            devices.at(cabinet->currentIndex())->setAckFault(static_cast<CabinetSession::AckFault>(choice));
    });
    connect(repeatFrame, &QPushButton::clicked, this, [this] {
        if (cabinet->currentIndex() >= 0)
            devices.at(cabinet->currentIndex())->publishLocker(table->currentRow(), true);
    });
    connect(invalidJson, &QPushButton::clicked, this, [this] {
        if (cabinet->currentIndex() >= 0)
            devices.at(cabinet->currentIndex())->sendMalformedTestFrame();
    });
    connect(dropConnection, &QPushButton::clicked, this, [this] {
        if (cabinet->currentIndex() >= 0)
            devices.at(cabinet->currentIndex())->simulateDisconnect();
    });
    connect(pauseHeartbeat, &QCheckBox::toggled, this, [this](bool paused) {
        if (testMode->isChecked() && cabinet->currentIndex() >= 0)
            devices.at(cabinet->currentIndex())->setHeartbeatPaused(paused);
    });
    connect(shortDoorTimeout, &QCheckBox::toggled, this, [this](bool enabled) {
        for (auto *device : devices)
            device->setShortDoorTimeout(enabled);
        updateControls();
    });
    connect(jamDoor, &QCheckBox::toggled, this, [this](bool enabled) {
        const int index = cabinet->currentIndex();
        if (testMode->isChecked() && index >= 0)
            devices.at(index)->setDoorJammed(table->currentRow(), enabled);
    });
    connect(apply, &QPushButton::clicked, this, &SimulatorWindow::applyState);
    connect(putParcel, &QPushButton::clicked, this, [this] { applyParcelAction(ParcelAction::Put); });
    connect(takeParcel, &QPushButton::clicked, this, [this] { applyParcelAction(ParcelAction::Take); });
    connect(closeDepositDoor, &QPushButton::clicked, this, [this] { applyParcelAction(ParcelAction::Close); });
    connect(reset, &QPushButton::clicked, this, &SimulatorWindow::resetState);

    notice->setToolTip(store.filePath());
    notice->setText(store.isReady() ? tr("演示快照已就绪")
                                    : tr("无法使用演示快照：%1").arg(store.loadError()));
    showCabinet();
}

void SimulatorWindow::buildUi()
{
    setWindowTitle(tr("LockerHub · 独立柜机模拟器"));
    resize(900, 740);
    setMinimumSize(690, 565);
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("simulatorSurface"));
    setCentralWidget(root);
    auto *outer = new QVBoxLayout(root);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(10);

    auto *title = new QLabel(tr("独立柜机模拟器"), root);
    title->setObjectName(QStringLiteral("simulatorTitle"));
    outer->addWidget(title);

    auto *endpoint = new QHBoxLayout;
    auto *hostLabel = new QLabel(tr("主端地址"), root);
    host = new QLineEdit(QStringLiteral("127.0.0.1"), root);
    host->setObjectName(QStringLiteral("serverHost"));
    host->setMaxLength(253);
    hostLabel->setBuddy(host);
    auto *portLabel = new QLabel(tr("端口"), root);
    port = new QSpinBox(root);
    port->setObjectName(QStringLiteral("serverPort"));
    port->setRange(1, 65535);
    port->setValue(9000);
    portLabel->setBuddy(port);
    connectAll = new QPushButton(tr("连接全部"), root);
    connectAll->setObjectName(QStringLiteral("connectAll"));
    disconnectAll = new QPushButton(tr("断开全部"), root);
    endpoint->addWidget(hostLabel);
    endpoint->addWidget(host, 1);
    endpoint->addWidget(portLabel);
    endpoint->addWidget(port);
    endpoint->addWidget(connectAll);
    endpoint->addWidget(disconnectAll);
    outer->addLayout(endpoint);

    auto *picker = new QHBoxLayout;
    auto *cabinetLabel = new QLabel(tr("柜机"), root);
    cabinet = new QComboBox(root);
    cabinet->setObjectName(QStringLiteral("cabinetPicker"));
    cabinetLabel->setBuddy(cabinet);
    connection = new QLabel(root);
    connection->setObjectName(QStringLiteral("deviceConnection"));
    toggle = new QPushButton(root);
    toggle->setObjectName(QStringLiteral("toggleConnection"));
    picker->addWidget(cabinetLabel);
    picker->addWidget(cabinet);
    picker->addWidget(toggle);
    picker->addWidget(connection);
    picker->addStretch();
    outer->addLayout(picker);

    auto *workspace = new QHBoxLayout;
    table = new QTableWidget(0, 5, root);
    table->setObjectName(QStringLiteral("lockerTable"));
    table->setHorizontalHeaderLabels({tr("格口"), tr("规格"), tr("柜门"), tr("占用"), tr("健康")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->setDefaultSectionSize(26);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    workspace->addWidget(table, 1);

    auto *sidebar = new QWidget(root);
    sidebar->setObjectName(QStringLiteral("simulatorSidebar"));
    sidebar->setMinimumWidth(234);
    auto *actions = new QVBoxLayout(sidebar);
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    auto *depositPanel = new QGroupBox(tr("存取件操作"), sidebar);
    auto *depositButtons = new QGridLayout(depositPanel);
    putParcel = new QPushButton(tr("模拟放入"), depositPanel);
    putParcel->setObjectName(QStringLiteral("putDepositParcel"));
    closeDepositDoor = new QPushButton(tr("关闭柜门"), depositPanel);
    closeDepositDoor->setObjectName(QStringLiteral("closeDepositDoor"));
    takeParcel = new QPushButton(tr("模拟取出"), depositPanel);
    takeParcel->setObjectName(QStringLiteral("takePickupParcel"));
    depositButtons->addWidget(putParcel, 0, 0);
    depositButtons->addWidget(takeParcel, 0, 1);
    depositButtons->addWidget(closeDepositDoor, 1, 0, 1, 2);
    actions->addWidget(depositPanel);

    auto *editor = new QGroupBox(tr("本地测试状态"), sidebar);
    auto *editorLayout = new QVBoxLayout(editor);
    editorLayout->setSpacing(6);
    auto *settingsScroll = new QScrollArea(editor);
    settingsScroll->setObjectName(QStringLiteral("localTestSettingsScroll"));
    settingsScroll->setWidgetResizable(true);
    settingsScroll->setFrameShape(QFrame::NoFrame);
    settingsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    settingsScroll->setMinimumHeight(52);
    auto *settingsBody = new QWidget(settingsScroll);
    auto *form = new QFormLayout(settingsBody);
    form->setContentsMargins(1, 0, 4, 2);
    form->setVerticalSpacing(5);
    form->setSizeConstraint(QLayout::SetMinimumSize);
    testMode = new QCheckBox(tr("启用测试模式"), settingsBody);
    testMode->setObjectName(QStringLiteral("testMode"));
    testMode->setToolTip(tr("测试模式仅可使用本机环回地址。"));
    pauseHeartbeat = new QCheckBox(tr("暂停当前柜机心跳"), settingsBody);
    pauseHeartbeat->setObjectName(QStringLiteral("pauseHeartbeat"));
    form->addRow(testMode);
    form->addRow(pauseHeartbeat);
    shortDoorTimeout = new QCheckBox(tr("新开门限时 %1 秒").arg(DoorTiming::TestAutoCloseMs / 1000), settingsBody);
    shortDoorTimeout->setObjectName(QStringLiteral("shortDoorTimeout"));
    shortDoorTimeout->setToolTip(tr("仅对随后开启的柜门生效。请在维护开门或存取件之前设置。"));
    jamDoor = new QCheckBox(tr("当前格口模拟卡门"), settingsBody);
    jamDoor->setObjectName(QStringLiteral("jamCurrentDoor"));
    jamDoor->setToolTip(tr("仅对模拟器中选中的格口生效。开门限时到达后触发故障。"));
    doorTimeoutNotice = new QLabel(settingsBody);
    doorTimeoutNotice->setObjectName(QStringLiteral("doorTimeoutNotice"));
    doorTimeoutNotice->setWordWrap(true);
    form->addRow(shortDoorTimeout);
    form->addRow(doorTimeoutNotice);
    form->addRow(jamDoor);
    door = new QComboBox(settingsBody);
    door->setObjectName(QStringLiteral("testDoor"));
    door->addItem(tr("关闭"), QStringLiteral("CLOSED"));
    door->addItem(tr("开启"), QStringLiteral("OPEN"));
    door->addItem(tr("未知"), QStringLiteral("UNKNOWN"));
    occupancy = new QComboBox(settingsBody);
    occupancy->setObjectName(QStringLiteral("testOccupancy"));
    occupancy->addItem(tr("空闲"), QStringLiteral("EMPTY"));
    occupancy->addItem(tr("占用"), QStringLiteral("OCCUPIED"));
    occupancy->addItem(tr("未知"), QStringLiteral("UNKNOWN"));
    health = new QComboBox(settingsBody);
    health->setObjectName(QStringLiteral("testHealth"));
    health->addItem(tr("正常"), QStringLiteral("NORMAL"));
    health->addItem(tr("故障"), QStringLiteral("FAULT"));
    health->addItem(tr("未知"), QStringLiteral("UNKNOWN"));
    apply = new QPushButton(tr("保存并上报选中格口"), editor);
    apply->setObjectName(QStringLiteral("saveLocker"));
    reset = new QPushButton(tr("重置演示快照…"), editor);
    reset->setObjectName(QStringLiteral("resetSnapshot"));
    for (auto *button : {apply, reset})
        button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    form->addRow(tr("柜门"), door);
    form->addRow(tr("占用"), occupancy);
    form->addRow(tr("健康"), health);
    settingsScroll->setWidget(settingsBody);
    editorLayout->addWidget(settingsScroll, 1);
    editorLayout->addWidget(apply);
    editorLayout->addWidget(reset);
    actions->addWidget(editor, 1);
    workspace->addWidget(sidebar);
    outer->addLayout(workspace, 1);

    auto *faultPanel = new QGroupBox(tr("本机通信故障（当前柜机）"), root);
    auto *faultLayout = new QHBoxLayout(faultPanel);
    ackFault = new QComboBox(faultPanel);
    ackFault->setObjectName(QStringLiteral("ackFault"));
    ackFault->addItems({tr("ACK 正常"), tr("下一次门控 ACK 延迟 4 秒"), tr("丢弃下一次门控 ACK")});
    repeatFrame = new QPushButton(tr("重复状态帧"), faultPanel);
    repeatFrame->setObjectName(QStringLiteral("repeatTestFrame"));
    invalidJson = new QPushButton(tr("错误 JSON"), faultPanel);
    invalidJson->setObjectName(QStringLiteral("invalidTestJson"));
    dropConnection = new QPushButton(tr("模拟断线"), faultPanel);
    dropConnection->setObjectName(QStringLiteral("testDisconnect"));
    dropConnection->setToolTip(tr("中断当前连接，模拟器随后自动重连。"));
    faultLayout->addWidget(ackFault, 1);
    faultLayout->addWidget(repeatFrame);
    faultLayout->addWidget(invalidJson);
    faultLayout->addWidget(dropConnection);
    outer->addWidget(faultPanel);

    notice = new QLabel(root);
    notice->setObjectName(QStringLiteral("snapshotNotice"));
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    notice->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *logHeading = new QHBoxLayout;
    auto *logLabel = new QLabel(tr("连接与发送日志"), root);
    logHeading->addWidget(logLabel);
    logHeading->addWidget(notice, 1);
    outer->addLayout(logHeading);
    activity = new QPlainTextEdit(root);
    activity->setObjectName(QStringLiteral("activityLog"));
    activity->setReadOnly(true);
    activity->setMaximumBlockCount(300);
    activity->setMinimumHeight(44);
    activity->setMaximumHeight(78);
    outer->addWidget(activity);

    setStyleSheet(QStringLiteral(R"(
        QWidget#simulatorSurface { background: #edf2f6; color: #18334b; }
        QLabel#simulatorTitle { color: #142b40; font-size: 26px; font-weight: bold; }
        QLabel#deviceConnection { color: #0d615c; padding: 4px 8px; }
        QGroupBox { font-weight: bold; }
        QPushButton { background: #ffffff; border: 1px solid #9eb2c2; border-radius: 4px; padding: 5px 10px; }
        QPushButton:hover { border-color: #0f766e; }
        QPushButton:disabled { color: #66788a; background: #e1e8ee; }
        QHeaderView::section { background: #19374e; color: #ffffff; border: 0; padding: 5px; }
        QTableWidget { gridline-color: #dbe5ec; alternate-background-color: #f1f6fa; }
        QTableWidget::item:selected { background: #d1e9e6; color: #142b40; }
    )"));
}

void SimulatorWindow::updateControls()
{
    const int index = cabinet->currentIndex();
    auto *selected = index >= 0 ? devices.at(index) : nullptr;
    const auto active = std::count_if(devices.cbegin(), devices.cend(),
                                     [](auto *device) { return device->isRequested(); });
    const bool endpointReady = store.isReady() && !host->text().trimmed().isEmpty();
    const bool selectedActive = selected && selected->isRequested();
    connection->setText(selected ? selected->status() : tr("无柜机"));
    toggle->setText(selectedActive ? tr("断开当前柜机") : tr("连接当前柜机"));
    toggle->setEnabled(selected && (endpointReady || selectedActive));
    host->setEnabled(active == 0);
    port->setEnabled(active == 0);
    connectAll->setEnabled(endpointReady && active < devices.size());
    disconnectAll->setEnabled(active > 0);

    const bool local = QHostAddress(endpoint(host->text())).isLoopback();
    testMode->setEnabled(local);
    const bool testing = local && testMode->isChecked();
    const QSignalBlocker pauseBlocker(pauseHeartbeat);
    pauseHeartbeat->setChecked(selected && selected->isHeartbeatPaused());
    pauseHeartbeat->setEnabled(testing && selectedActive);
    const bool editable = testing && store.isReady() && table->currentRow() >= 0;
    door->setEnabled(editable);
    occupancy->setEnabled(editable);
    health->setEnabled(editable);
    apply->setEnabled(editable);
    reset->setEnabled(active == 0 && store.canReset());
    const bool registered = selected && selected->isRegistered();
    const int row = table->currentRow();
    const bool injecting = selected && selected->canInject();
    const QSignalBlocker ackBlocker(ackFault);
    ackFault->setCurrentIndex(selected ? static_cast<int>(selected->nextAckFault()) : 0);
    ackFault->setEnabled(injecting);
    repeatFrame->setEnabled(injecting && row >= 0);
    invalidJson->setEnabled(injecting);
    dropConnection->setEnabled(injecting);
    shortDoorTimeout->setEnabled(testing);
    const int timeout = testing && shortDoorTimeout->isChecked() ? DoorTiming::TestAutoCloseMs : DoorTiming::AutoCloseMs;
    doorTimeoutNotice->setText(tr("新开门自动关闭：%1 秒").arg(timeout / 1000));
    const QSignalBlocker jamBlocker(jamDoor);
    jamDoor->setChecked(selected && selected->isDoorJammed(row));
    jamDoor->setEnabled(testing && selected && row >= 0);
    putParcel->setEnabled(registered && store.canApplyParcelAction(index, row, ParcelAction::Put));
    takeParcel->setEnabled(registered && store.canApplyParcelAction(index, row, ParcelAction::Take));
    closeDepositDoor->setEnabled(registered && store.canApplyParcelAction(index, row, ParcelAction::Close));
}

void SimulatorWindow::showCabinet()
{
    const int index = cabinet->currentIndex();
    {
        const QSignalBlocker blocker(table);
        const int previous = table->currentRow();
        table->clearContents();
        table->setRowCount(0);
        if (index >= 0) {
            const auto &rows = store.cabinets().at(index).lockers;
            table->setRowCount(rows.size());
            for (int row = 0; row < rows.size(); ++row)
                refreshLockerRow(index, row);
            if (!rows.isEmpty())
                table->setCurrentCell(qBound(0, previous, table->rowCount() - 1), 0);
        }
    }
    showLocker();
}

void SimulatorWindow::refreshLockerRow(int cabinetIndex, int row)
{
    const auto locker = store.cabinets().at(cabinetIndex).lockers.at(row).toObject();
    const auto textFor = [&locker](QComboBox *combo, const QString &key) {
        return combo->itemText(combo->findData(locker.value(key).toString()));
    };
    const QStringList cells{locker.value("locker_id").toString(), locker.value("size").toString(),
        textFor(door, QStringLiteral("door")), textFor(occupancy, QStringLiteral("occupancy")),
        textFor(health, QStringLiteral("health"))};
    for (int column = 0; column < cells.size(); ++column) {
        if (auto *item = table->item(row, column))
            item->setText(cells.at(column));
        else
            table->setItem(row, column, new QTableWidgetItem(cells.at(column)));
    }
}

void SimulatorWindow::showLocker()
{
    const int index = cabinet->currentIndex();
    const int row = table->currentRow();
    if (index >= 0 && row >= 0) {
        const auto state = store.cabinets().at(index).lockers.at(row).toObject();
        door->setCurrentIndex(door->findData(state.value("door").toString()));
        occupancy->setCurrentIndex(occupancy->findData(state.value("occupancy").toString()));
        health->setCurrentIndex(health->findData(state.value("health").toString()));
    }
    updateControls();
}

void SimulatorWindow::applyState()
{
    if (!testMode->isChecked())
        return;

    const int index = cabinet->currentIndex();
    const int row = table->currentRow();
    if (index < 0 || row < 0)
        return;
    const bool wasFault = store.cabinets().at(index).lockers.at(row).toObject().value("health").toString() == "FAULT";
    QString error;
    if (!store.update(index, row, door->currentData().toString(), occupancy->currentData().toString(),
                      health->currentData().toString(), error)) {
        notice->setText(tr("保存失败：%1").arg(error));
        showLocker();
        return;
    }
    const auto &lockers = store.cabinets().at(index).lockers;
    auto *device = devices.at(index);
    device->setLockers(lockers);
    const auto id = lockers.at(row).toObject().value("locker_id").toString();
    const bool reported = device->publishLocker(row);
    if (reported && wasFault && health->currentData().toString() == "NORMAL")
        device->publishHealthRecovery(row);
    notice->setText(reported ? tr("已保存并发送 %1 的状态。").arg(id)
        : tr("已保存 %1 的本地状态。下次注册时包含在快照中。").arg(id));
    showCabinet();
}

void SimulatorWindow::applyParcelAction(ParcelAction action)
{
    const int index = cabinet->currentIndex();
    const int row = table->currentRow();
    if (index < 0 || !devices.at(index)->isRegistered())
        return;

    QString error;
    if (!store.applyParcelAction(index, row, action, error)) {
        notice->setText(tr("存取件操作失败：%1").arg(error));
        return;
    }

    auto *device = devices.at(index);
    const auto &lockers = store.cabinets().at(index).lockers;
    const auto id = lockers.at(row).toObject().value("locker_id").toString();
    device->setLockers(lockers);
    if (device->publishLocker(row)) {
        notice->setText((action == ParcelAction::Put ? tr("已放入 %1 并上报占用。")
            : action == ParcelAction::Take ? tr("已从 %1 取出并上报空闲。")
                                           : tr("已关闭 %1 并上报柜门状态。")).arg(id));
    } else {
        notice->setText(tr("已保存 %1 的本地状态，上报未完成。").arg(id));
    }
    showCabinet();
}

void SimulatorWindow::resetState()
{
    QMessageBox confirm(QMessageBox::Question, tr("重置演示快照"),
        tr("将三个柜机的所有格口恢复为关闭、空闲、正常。是否替换当前模拟器快照？"),
        QMessageBox::Yes | QMessageBox::No, this);
    confirm.button(QMessageBox::Yes)->setText(tr("重置"));
    confirm.button(QMessageBox::No)->setText(tr("取消"));
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes)
        return;

    QString error;
    if (!store.reset(error)) {
        notice->setText(tr("重置失败：%1").arg(error));
        return;
    }
    for (int i = 0; i < devices.size(); ++i)
        devices.at(i)->setLockers(store.cabinets().at(i).lockers);
    notice->setText(tr("演示快照已重置"));
    log(tr("已重置本地演示快照"));
    showCabinet();
}

void SimulatorWindow::log(const QString &text)
{
    activity->appendPlainText(QStringLiteral("%1  %2")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), text.left(240)));
}
