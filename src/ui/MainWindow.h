#ifndef LOCKERHUB_MAINWINDOW_H
#define LOCKERHUB_MAINWINDOW_H

#include <QMainWindow>

#include <memory>

class QLabel;
class CabinetSelection;
class LockerService;
class DatabaseManager;
class LockerRepository;
class QLockFile;
class TcpServer;
class DeviceSync;
class CommandTracker;
class ParcelService;
class AlarmService;
class OperationReviewService;

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(const QString &databaseFile, QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void setupNavigation();
    void setupStatusBar();
    QWidget *createConnectionPage();
    void updateClock();
    void setupDatabase(const QString &filePath);

    std::unique_ptr<Ui::MainWindow> ui;
    std::unique_ptr<QLockFile> databaseOwner;
    std::unique_ptr<DatabaseManager> database;
    std::unique_ptr<LockerRepository> repository;
    LockerService *service;
    CabinetSelection *selection;
    TcpServer *tcpServer;
    DeviceSync *sync;
    CommandTracker *commands;
    ParcelService *parcels;
    AlarmService *alarms = nullptr;
    OperationReviewService *operationReview = nullptr;
    QLabel *clockLabel = nullptr;
};

#endif
