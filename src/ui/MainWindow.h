#ifndef LOCKERHUB_MAINWINDOW_H
#define LOCKERHUB_MAINWINDOW_H

#include <QMainWindow>

#include <memory>

class QLabel;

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
    QLabel *clockLabel = nullptr;
};

#endif
