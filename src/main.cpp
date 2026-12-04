#include "ui/MainWindow.h"
#include "database/DatabaseManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QDebug>
#include <QScreen>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("LockerHub"));

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption databaseFile(QStringLiteral("database-file"),
        QObject::tr("为测试指定独立 SQLite 文件。"), QStringLiteral("path"));
    parser.addOption(databaseFile);
    parser.process(app);

    QFile theme(QStringLiteral(":/lockerhub/theme.qss"));
    if (theme.open(QIODevice::ReadOnly)) {
        app.setStyleSheet(QString::fromUtf8(theme.readAll()));
    } else {
        qWarning() << "Could not load LockerHub theme:" << theme.errorString();
    }

    const QString path = parser.isSet(databaseFile) ? parser.value(databaseFile)
                                                    : DatabaseManager::defaultDatabasePath();
    MainWindow window(path);
    window.show();

    // 窗口装饰和任务栏也占用工作区，空间不足时优先让状态栏可见。
    const QRect workArea = window.screen()->availableGeometry();
    const QSize frameMargins = window.frameGeometry().size() - window.size();
    const QSize availableSize = workArea.size() - frameMargins;
    window.resize(window.size().boundedTo(availableSize).expandedTo(window.minimumSize()));

    const QRect frame = window.frameGeometry();
    const int right = qMax(workArea.left(), workArea.right() - frame.width() + 1);
    const int bottom = qMax(workArea.top(), workArea.bottom() - frame.height() + 1);
    window.move(qBound(workArea.left(), frame.x(), right),
                qBound(workArea.top(), frame.y(), bottom));
    return app.exec();
}
