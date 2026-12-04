#include "MainWindow.h"
#include "CabinetPage.h"
#include "CabinetSelection.h"
#include "CampusPage.h"
#include "PlaceholderPage.h"
#include "ui_MainWindow.h"
#include "../database/DatabaseManager.h"
#include "../services/LockerService.h"

#include <QButtonGroup>
#include <QDateTime>
#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <algorithm>

MainWindow::MainWindow(const QString &databaseFile, QWidget *parent)
    : QMainWindow(parent),
      ui(std::make_unique<Ui::MainWindow>()),
      database(std::make_unique<DatabaseManager>()),
      service(new LockerService(this)),
      selection(new CabinetSelection(service, this))
{
    ui->setupUi(this);
    setupNavigation();
    setupStatusBar();
    setupDatabase(databaseFile);
}

MainWindow::~MainWindow() = default;

void MainWindow::setupDatabase(const QString &filePath)
{
    const bool ready = database->open(filePath, service->cabinets());
    auto *indicator = new QLabel(ready ? tr("数据库就绪") : tr("数据库不可用"), ui->masthead);
    indicator->setObjectName(QStringLiteral("databaseStatus"));
    indicator->setProperty("ready", ready);
    if (ready) {
        indicator->setToolTip(QDir::toNativeSeparators(filePath));
    }
    ui->mastheadLayout->insertWidget(ui->mastheadLayout->count() - 1, indicator);

    if (!ready) {
        auto *message = new QLabel(tr("数据库初始化失败：%1").arg(database->errorText()), ui->workspace);
        message->setObjectName(QStringLiteral("databaseError"));
        message->setTextFormat(Qt::PlainText);
        message->setWordWrap(true);
        message->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui->workspaceLayout->insertWidget(0, message);
    }
}

void MainWindow::setupNavigation()
{
    auto *cabinetPage = new CabinetPage(selection, service, ui->pages);
    auto *campusPage = new CampusPage(selection, service, ui->pages);
    struct PageDefinition {
        const char *id;
        QString title;
        QString description;
        QWidget *content = nullptr;
    };

    const PageDefinition pages[] = {
        {"cabinet", tr("柜机控制"), {}, cabinetPage},
        {"campus", tr("校园分布"), {}, campusPage},
        {"parcels", tr("存取件"), tr("按步骤办理存件和取件，并查看处理状态。")},
        {"records", tr("运营记录"), tr("查询包裹记录与柜机操作记录。")},
        {"alerts", tr("异常事件"), tr("查看告警进展，并定位相关柜机或格口。")},
        {"traffic", tr("通信调试"), tr("查看管理端和模拟器的报文与连接情况。")},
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
    connect(navigation, &QButtonGroup::idClicked, ui->pages, &QStackedWidget::setCurrentIndex);
    connect(ui->pages, &QStackedWidget::currentChanged, navigation, [navigation](int index) {
        if (auto *button = navigation->button(index)) {
            button->setChecked(true);
        }
    });

    ui->pages->setCurrentIndex(0);
    navigation->button(ui->pages->currentIndex())->setChecked(true);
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

    auto *pending = new QLabel(tr("待应答命令：未知"), ui->statusBar);
    pending->setObjectName(QStringLiteral("pendingStatus"));
    ui->statusBar->addWidget(pending, 1);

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
