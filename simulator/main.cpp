#include "SimulatorWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QStandardPaths>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("LockerSimulator"));

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption fileOption(QStringLiteral("snapshot-file"),
        QObject::tr("指定独立的模拟器 JSON 快照文件。"), QStringLiteral("path"));
    parser.addOption(fileOption);
    parser.process(app);

    const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto path = parser.isSet(fileOption) ? parser.value(fileOption)
                                             : QDir(root).filePath(QStringLiteral("device-state.json"));
    SimulatorWindow window(path);
    window.show();
    return app.exec();
}
