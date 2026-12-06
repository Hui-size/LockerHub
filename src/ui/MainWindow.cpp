#include "MainWindow.h"
#include "CabinetPage.h"
#include "CabinetSelection.h"
#include "CampusPage.h"
#include "PlaceholderPage.h"
#include "ParcelPage.h"
#include "ParcelReviewDialog.h"
#include "OperationReviewDialog.h"
#include "OperationsPage.h"
#include "AlarmPage.h"
#include "TrafficLogPanel.h"
#include "ui_MainWindow.h"
#include "../database/DatabaseManager.h"
#include "../database/LockerRepository.h"
#include "../services/LockerService.h"
#include "../network/TcpServer.h"
#include "../services/DeviceSync.h"
#include "../services/DoorMonitor.h"
#include "../services/AlarmService.h"
#include "../services/OperationReviewService.h"
#include "../services/CommandTracker.h"
#include "../services/ParcelService.h"

#include <QButtonGroup>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTimer>
#include <algorithm>

MainWindow::MainWindow(const QString &databaseFile, QWidget *parent)
    : QMainWindow(parent),
      ui(std::make_unique<Ui::MainWindow>()),
      database(std::make_unique<DatabaseManager>()),
      repository(std::make_unique<LockerRepository>(*database)),
      service(new LockerService(this)),
      selection(new CabinetSelection(service, this)),
      tcpServer(new TcpServer(this)),
      sync(new DeviceSync(tcpServer, service, this)),
      commands(new CommandTracker(tcpServer, sync, service, repository.get(), this)),
      parcels(new ParcelService(service, repository.get(), commands, this))
{
    ui->setupUi(this);
    setupDatabase(databaseFile);
    alarms = new AlarmService(service, database->isReady() ? repository.get() : nullptr, this);
    if (operationReview) {
        connect(operationReview, &OperationReviewService::settled, alarms,
                [this](const QString &cabinet, const QString &locker, const QString &) {
            alarms->resolve(cabinet, locker, QStringLiteral("state_conflict"));
            alarms->resolve(cabinet, locker, QStringLiteral("command_timeout"));
        });
    }
    new DoorMonitor(tcpServer, service, alarms, this);
    connect(commands, &CommandTracker::anomalyRaised, alarms, &AlarmService::raise);
    connect(commands, &CommandTracker::reviewSynchronized, alarms, [this](const QString &cabinet, const QString &locker) {
        alarms->resolve(cabinet, locker, QStringLiteral("state_conflict"));
    });
    connect(sync, &DeviceSync::snapshotRejected, alarms, [this](const QString &cabinet) {
        alarms->raise(cabinet, {}, QStringLiteral("state_conflict"), tr("全量快照与柜机配置不一致"));
    });
    connect(sync, &DeviceSync::snapshotApplied, alarms, [this](const QString &cabinet) {
        alarms->resolve(cabinet, {}, QStringLiteral("state_conflict"));
    });
    connect(sync, &DeviceSync::lockerReportApplied, alarms, [this](const LockerProtocol::Message &message) {
        if (message.payload.value("door").toString() == "CLOSED" &&
            message.payload.value("health").toString() == "NORMAL") {
            alarms->resolve(message.deviceId, message.payload.value("locker_id").toString(),
                            QStringLiteral("command_timeout"));
        }
    });
    auto *doorNotice = new QLabel(ui->workspace);
    doorNotice->setObjectName(QStringLiteral("doorAlarmNotice"));
    doorNotice->setTextFormat(Qt::PlainText);
    doorNotice->setWordWrap(true);
    ui->workspaceLayout->insertWidget(0, doorNotice);
    const auto updateDoorNotice = [this, doorNotice] {
        const auto ids = alarms->openLockers(QStringLiteral("door_close_timeout"));
        doorNotice->setText(ids.isEmpty() ? QString{} : tr("柜门关闭超时：%1").arg(ids.join(QStringLiteral("、"))));
        doorNotice->setVisible(!ids.isEmpty());
    };
    connect(alarms, &AlarmService::changed, doorNotice, updateDoorNotice);
    updateDoorNotice();
    setupNavigation();
    setupStatusBar();
}

MainWindow::~MainWindow()
{
    disconnect(service, nullptr, alarms, nullptr);
    tcpServer->stop();
}

void MainWindow::setupDatabase(const QString &filePath)
{
    QString error;
    int pendingAtStartup = 0;
    if (!database->open(filePath, service->cabinets())) {
        error = database->errorText();
    } else {
        // 同一数据库只允许一个运行中的主窗口执行重启恢复。
        const QString canonicalPath = QFileInfo(filePath).canonicalFilePath();
        if (canonicalPath.isEmpty()) {
            error = tr("无法确定数据库的运行锁路径");
        } else {
            databaseOwner = std::make_unique<QLockFile>(canonicalPath + QStringLiteral(".owner.lock"));
            databaseOwner->setStaleLockTime(0);
        }
        if (databaseOwner && !databaseOwner->tryLock()) {
            error = databaseOwner->error() == QLockFile::LockFailedError
                ? tr("数据库正在被另一个 LockerHub 实例使用")
                : tr("无法取得数据库运行锁");
        } else if (databaseOwner) {
            int recovered = 0;
            if (!repository->recoverUnfinished(QDateTime::currentDateTimeUtc(), recovered) ||
                !repository->countPendingReview(pendingAtStartup)) {
                error = repository->errorText();
            }
        }
        if (!error.isEmpty()) {
            database->close();
            databaseOwner.reset();
        }
    }
    const bool ready = database->isReady();
    auto *indicator = new QLabel(ready ? tr("数据库就绪") : tr("数据库不可用"), ui->masthead);
    indicator->setObjectName(QStringLiteral("databaseStatus"));
    indicator->setProperty("ready", ready);
    if (ready) {
        indicator->setToolTip(QDir::toNativeSeparators(filePath));
    }
    ui->mastheadLayout->insertWidget(ui->mastheadLayout->count() - 1, indicator);

    if (!ready) {
        service->setAllocationHolds(std::nullopt);
        auto *message = new QLabel(tr("数据库初始化失败：%1").arg(error), ui->workspace);
        message->setObjectName(QStringLiteral("databaseError"));
        message->setTextFormat(Qt::PlainText);
        message->setWordWrap(true);
        message->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui->workspaceLayout->insertWidget(0, message);
        return;
    }

    operationReview = new OperationReviewService(tcpServer, sync, commands, service, repository.get(), this);
    connect(operationReview, &OperationReviewService::settled, commands,
            [this](const QString &, const QString &locker, const QString &operation) {
        commands->reviewCleared(locker, operation);
    });
    auto *reviewBar = new QWidget(ui->workspace);
    auto *reviewLayout = new QHBoxLayout(reviewBar);
    reviewLayout->setContentsMargins(0, 0, 0, 0);
    auto *notice = new QLabel(reviewBar);
    notice->setObjectName(QStringLiteral("databaseNotice"));
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    auto *reviewButton = new QPushButton(tr("处理待核对包裹…"), reviewBar);
    reviewButton->setObjectName(QStringLiteral("openParcelReview"));
    auto *operationButton = new QPushButton(tr("核对不确定操作…"), reviewBar);
    operationButton->setObjectName(QStringLiteral("openOperationReview"));
    reviewLayout->addWidget(notice, 1);
    reviewLayout->addWidget(reviewButton);
    reviewLayout->addWidget(operationButton);
    ui->workspaceLayout->insertWidget(0, reviewBar);
    connect(reviewButton, &QPushButton::clicked, this, [this] {
        ParcelReviewDialog dialog(repository.get(), commands, this);
        dialog.exec();
    });
    connect(operationButton, &QPushButton::clicked, this, [this] {
        OperationReviewDialog dialog(operationReview, this);
        dialog.exec();
    });
    const auto refreshNotice = [this, notice, reviewBar, reviewButton, operationButton](QString errorText, bool readHolds) {
        QSet<QString> held;
        int parcels = 0, pending = 0;
        if (!repository->countPendingReview(pending) && errorText.isEmpty())
            errorText = repository->errorText();
        if (readHolds) {
            if (repository->readAllocationHolds(held)) {
                service->setAllocationHolds(held);
            } else {
                service->setAllocationHolds(std::nullopt);
                if (errorText.isEmpty())
                    errorText = repository->errorText();
            }
        }
        if (!repository->countParcelsForReview(parcels) && errorText.isEmpty())
            errorText = repository->errorText();
        QList<LockerCommand> clears;
        if (!repository->readPendingReviewClears(clears) && errorText.isEmpty())
            errorText = repository->errorText();

        QStringList messages;
        if (!errorText.isEmpty())
            messages.append(errorText);
        if (pending > 0)
            messages.append(tr("待核对操作：%1 条。涉及的格口继续保留。").arg(pending));
        if (parcels > 0)
            messages.append(tr("待核对包裹：%1 件。涉及的格口不计入可用数。").arg(parcels));
        if (!clears.isEmpty())
            messages.append(tr("待模拟器确认清空：%1 个格口。").arg(clears.size()));
        notice->setText(messages.join(' '));
        reviewButton->setVisible(parcels > 0);
        operationButton->setVisible(pending > 0);
        reviewBar->setVisible(!messages.isEmpty());
    };
    refreshNotice({}, true);
    connect(commands, &CommandTracker::changed, notice, [refreshNotice] { refreshNotice({}, false); });
    connect(sync, &DeviceSync::reportApplied, this, [this, refreshNotice](int index, const QStringList &empty) {
        const auto *cabinet = service->cabinetAt(index);
        QString errorText;
        QStringList conflicts;
        if (!repository->reconcileEmptyStoredParcels(cabinet->id, empty, cabinet->receivedAt, conflicts))
            errorText = tr("包裹核对记录写入失败：%1").arg(repository->errorText());
        for (const auto &locker : conflicts)
            alarms->raise(cabinet->id, locker, QStringLiteral("state_conflict"), tr("在柜包裹的格口上报空闲"));
        if (!repository->saveCabinetCache(*cabinet) && errorText.isEmpty())
            errorText = tr("柜机历史缓存写入失败：%1").arg(repository->errorText());
        refreshNotice(errorText, true);
    });
}
void MainWindow::setupNavigation()
{
    auto *cabinetPage = new CabinetPage(selection, service, database->isReady() ? repository.get() : nullptr, commands, ui->pages);
    auto *campusPage = new CampusPage(selection, service, ui->pages);
    auto *parcelPage = new ParcelPage(parcels, ui->pages);
    parcelPage->setBusinessEnabled(database->isReady());
    auto *records = new OperationsPage(database->isReady() ? repository.get() : nullptr, service, ui->pages);
    auto *alarmPage = new AlarmPage(alarms, service->cabinets(), ui->pages);
    connect(alarmPage, &AlarmPage::locateRequested, this, [this, cabinetPage](const QString &id, const QString &locker) {
        const auto &cabinets = selection->cabinets();
        for (int index = 0; index < cabinets.size(); ++index) {
            if (cabinets.at(index).id == id) {
                selection->select(index);
                ui->pages->setCurrentWidget(cabinetPage);
                cabinetPage->locateLocker(locker);
                return;
            }
        }
    });
    connect(commands, &CommandTracker::changed, records, [records] {
        if (records->isVisible())
            records->reload();
    });
    struct PageDefinition {
        const char *id;
        QString title;
        QString description;
        QWidget *content = nullptr;
    };

    const PageDefinition pages[] = {
        {"cabinet", tr("柜机控制"), {}, cabinetPage},
        {"campus", tr("校园分布"), {}, campusPage},
        {"parcels", tr("存取件"), {}, parcelPage},
        {"records", tr("运营记录"), {}, records},
        {"alerts", tr("异常事件"), {}, alarmPage},
        {"traffic", tr("通信调试"), {}, createConnectionPage()},
    };

    auto *navigation = new QButtonGroup(this);
    navigation->setExclusive(true);

    for (const auto &definition : pages) {
        const QString id = QString::fromLatin1(definition.id);
        QWidget *page = definition.content;
        if (!page) {
            page = new PlaceholderPage(definition.title, definition.description, ui->pages);
        }
        page->setObjectName(id + QStringLiteral("Page"));
        const int index = ui->pages->addWidget(page);

        auto *button = new QPushButton(definition.title, ui->navigationBand);
        button->setObjectName(id + QStringLiteral("Button"));
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        navigation->addButton(button, index);
        ui->navigationLayout->addWidget(button);
    }

    ui->navigationLayout->addStretch();
    connect(campusPage, &CampusPage::enterCabinetRequested, this, [this, cabinetPage] {
        ui->pages->setCurrentWidget(cabinetPage);
    });
    connect(cabinetPage, &CabinetPage::depositRequested, this, [this, parcelPage] {
        const auto *cabinet = selection->current();
        ui->pages->setCurrentWidget(parcelPage);
        parcelPage->beginForCabinet(cabinet ? cabinet->id : QString{});
    });
    connect(cabinetPage, &CabinetPage::pickupRequested, this, [this, parcelPage] {
        ui->pages->setCurrentWidget(parcelPage);
        parcelPage->beginPickup();
    });
    connect(navigation, &QButtonGroup::idClicked, ui->pages, &QStackedWidget::setCurrentIndex);
    connect(ui->pages, &QStackedWidget::currentChanged, navigation, [navigation](int index) {
        if (auto *button = navigation->button(index)) {
            button->setChecked(true);
        }
    });

    ui->pages->setCurrentIndex(0);
    navigation->button(ui->pages->currentIndex())->setChecked(true);
}

QWidget *MainWindow::createConnectionPage()
{
    auto *page = new QWidget(ui->pages);
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    auto *surface = new QFrame(page);
    pageLayout->addWidget(surface);
    surface->setObjectName(QStringLiteral("workspaceSurface"));
    auto *layout = new QVBoxLayout(surface);
    layout->setContentsMargins(32, 32, 32, 32);
    layout->setSpacing(12);

    auto *title = new QLabel(tr("通信调试"), surface);
    title->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(title);

    auto *settings = new QHBoxLayout;
    auto *portLabel = new QLabel(tr("127.0.0.1 端口"), surface);
    auto *port = new QSpinBox(surface);
    port->setObjectName(QStringLiteral("listenerPort"));
    port->setRange(1, 65535);
    port->setValue(TcpServer::DefaultPort);
    portLabel->setBuddy(port);
    auto *toggle = new QPushButton(tr("启动服务"), surface);
    toggle->setObjectName(QStringLiteral("listenerToggle"));
    settings->addWidget(portLabel);
    settings->addWidget(port);
    settings->addWidget(toggle);
    settings->addStretch();
    layout->addLayout(settings);

    auto *status = new QLabel(surface);
    status->setObjectName(QStringLiteral("listenerState"));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *count = new QLabel(surface);
    count->setObjectName(QStringLiteral("registeredDevices"));
    layout->addWidget(count);
    layout->addWidget(new TrafficLogPanel(tcpServer, surface), 1);

    const auto updateListening = [this, port, toggle, status] {
        const bool listening = tcpServer->isListening();
        port->setEnabled(!listening);
        toggle->setText(listening ? tr("停止服务") : tr("启动服务"));
        status->setText(listening ? tr("正在监听 127.0.0.1:%1").arg(tcpServer->port())
                                  : tr("未启动"));
    };
    const auto updateCount = [this, count] {
        count->setText(tr("已注册会话：%1").arg(tcpServer->registeredCount()));
    };
    connect(tcpServer, &TcpServer::listeningChanged, surface, updateListening);
    connect(tcpServer, &TcpServer::deviceRegistered, surface, updateCount);
    connect(tcpServer, &TcpServer::deviceDisconnected, surface, updateCount);
    connect(toggle, &QPushButton::clicked, surface, [this, port, status] {
        if (tcpServer->isListening()) {
            tcpServer->stop();
        } else if (!tcpServer->start(static_cast<quint16>(port->value()))) {
            status->setText(tr("无法监听 127.0.0.1:%1，端口可能已被占用。%2")
                            .arg(port->value()).arg(tcpServer->listenError()));
        }
    });
    updateListening();
    updateCount();
    return page;
}

void MainWindow::setupStatusBar()
{
    ui->statusBar->setSizeGripEnabled(false);

    // 通信与设备模型接入前，未知量保持未知，不以零值代替。
    auto *online = new QLabel(tr("在线柜机：未知"), ui->statusBar);
    online->setObjectName(QStringLiteral("onlineStatus"));
    ui->statusBar->addWidget(online, 1);
    connect(service, &LockerService::cabinetChanged, online, [this, online] {
        const auto &cabinets = service->cabinets();
        const auto onlineCount = std::count_if(cabinets.cbegin(), cabinets.cend(),
            [](const Cabinet &cabinet) { return cabinet.connection == ConnectionState::Online; });
        const auto unknownCount = std::count_if(cabinets.cbegin(), cabinets.cend(),
            [](const Cabinet &cabinet) { return cabinet.connection == ConnectionState::Unknown; });
        if (unknownCount == cabinets.size()) {
            online->setText(tr("在线柜机：未知"));
        } else {
            online->setText(tr("在线柜机：%1/%2").arg(onlineCount).arg(cabinets.size()));
        }
    });

    auto *current = new QLabel(ui->statusBar);
    current->setObjectName(QStringLiteral("cabinetStatus"));
    ui->statusBar->addWidget(current, 1);
    const auto updateCurrent = [this, current] {
        const auto *cabinet = selection->current();
        current->setText(cabinet ? tr("当前柜机：%1").arg(cabinet->id)
                                 : tr("当前柜机：未选择"));
    };
    connect(selection, &CabinetSelection::changed, current, updateCurrent);
    updateCurrent();

    auto *tcp = new QLabel(tr("TCP 监听：未启动"), ui->statusBar);
    tcp->setObjectName(QStringLiteral("tcpStatus"));
    ui->statusBar->addWidget(tcp, 1);
    const auto updateListener = [this, tcp] {
        const bool listening = tcpServer->isListening();
        tcp->setText(listening ? tr("TCP 监听：%1").arg(tcpServer->port())
                               : tr("TCP 监听：未启动"));
        ui->serviceStatus->setText(listening ? tr("服务监听中") : tr("服务未监听"));
    };
    connect(tcpServer, &TcpServer::listeningChanged, tcp, updateListener);
    updateListener();

    auto *pending = new QLabel(tr("待应答命令：未知"), ui->statusBar);
    pending->setObjectName(QStringLiteral("pendingStatus"));
    ui->statusBar->addWidget(pending, 1);
    const auto updatePending = [this, pending] {
        pending->setText(tr("待应答命令：%1").arg(commands->awaitingAck()));
    };
    connect(commands, &CommandTracker::changed, pending, updatePending);
    updatePending();

    clockLabel = new QLabel(ui->statusBar);
    clockLabel->setObjectName(QStringLiteral("clockStatus"));
    ui->statusBar->addPermanentWidget(clockLabel);

    auto *clockTimer = new QTimer(this);
    connect(clockTimer, &QTimer::timeout, this, &MainWindow::updateClock);
    updateClock();
    clockTimer->start(1000);
}

void MainWindow::updateClock()
{
    clockLabel->setText(tr("系统时间  %1").arg(
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
}
