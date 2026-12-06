#include "../../src/ui/MainWindow.h"
#include "../../src/widgets/CabinetView.h"

#include <QFile>
#include <QGraphicsProxyWidget>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtTest>

class DatabaseUiTest : public QObject
{
    Q_OBJECT

private slots:
    void parcelControlsFollowDatabaseReadiness_data();
    void parcelControlsFollowDatabaseReadiness();
};

void DatabaseUiTest::parcelControlsFollowDatabaseReadiness_data()
{
    QTest::addColumn<bool>("ready");
    QTest::newRow("writable database") << true;
    QTest::newRow("database path beneath regular file") << false;
}

void DatabaseUiTest::parcelControlsFollowDatabaseReadiness()
{
    QFETCH(bool, ready);
    QTemporaryDir sandbox;
    QVERIFY(sandbox.isValid());
    QString databaseFile = sandbox.filePath("lockerhub.sqlite");
    if (!ready) {
        QFile blocker(sandbox.filePath("not-a-directory"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        databaseFile = sandbox.filePath("not-a-directory/lockerhub.sqlite");
    }

    MainWindow window(databaseFile);
    const auto *database = window.findChild<QLabel *>("databaseStatus");
    QVERIFY(database);
    QCOMPARE(database->property("ready").toBool(), ready);
    const auto *view = window.findChild<CabinetView *>();
    QVERIFY(view);
    QWidget *touchPanel = nullptr;
    for (const auto *item : view->scene()->items()) {
        if (const auto *proxy = dynamic_cast<const QGraphicsProxyWidget *>(item)) {
            touchPanel = proxy->widget();
            if (touchPanel && touchPanel->objectName() == "touchScreen")
                break;
            touchPanel = nullptr;
        }
    }
    QVERIFY(touchPanel);
    for (const auto *name : {"touchDepositButton", "touchPickupButton"}) {
        const auto *button = touchPanel->findChild<QPushButton *>(QString::fromLatin1(name));
        QVERIFY(button);
        QCOMPARE(button->isEnabled(), ready);
    }
    for (const auto *name : {"depositSubmit", "pickupSubmit"}) {
        const auto *button = window.findChild<QPushButton *>(QString::fromLatin1(name));
        QVERIFY(button);
        QCOMPARE(button->isEnabled(), ready);
    }
}

QTEST_MAIN(DatabaseUiTest)
#include "DatabaseUiTest.moc"
