#pragma once

#include <QWidget>

class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QTableView;
class QTimer;
class TcpServer;
class TrafficLogModel;

class TrafficLogPanel final : public QWidget
{
    Q_OBJECT

public:
    explicit TrafficLogPanel(TcpServer *server, QWidget *parent = nullptr);
    bool saveSelected(const QString &path, QString &error) const;

private:
    void updateDetail();
    void exportSelected();

    TrafficLogModel *model;
    QTableView *table;
    QPlainTextEdit *detail;
    QCheckBox *pause;
    QPushButton *exportButton;
    QTimer *scrollTimer;
};
