#ifndef LOCKERHUB_MAINWINDOW_H
#define LOCKERHUB_MAINWINDOW_H

#include <QMainWindow>

#include <memory>

class QLabel;
class CabinetSelection;
class LockerService;

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void setupNavigation();
    void setupStatusBar();
    void updateClock();

    std::unique_ptr<Ui::MainWindow> ui;
    LockerService *service;
    CabinetSelection *selection;
    QLabel *clockLabel = nullptr;
};

#endif
