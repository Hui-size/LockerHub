#ifndef LOCKERHUB_MAINWINDOW_H
#define LOCKERHUB_MAINWINDOW_H

#include <QMainWindow>

#include <memory>

class QLabel;
class CabinetSelection;
class LockerService;
class DatabaseManager;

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
    void updateClock();
    void setupDatabase(const QString &filePath);

    std::unique_ptr<Ui::MainWindow> ui;
    std::unique_ptr<DatabaseManager> database;
    LockerService *service;
    CabinetSelection *selection;
    QLabel *clockLabel = nullptr;
};

#endif
