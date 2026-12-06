#include "TrafficLogPanel.h"

#include "../models/TrafficLogModel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace {
class TrafficFilter final : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setFilters(const QString &selectedDirection, const QString &selectedType,
                    const QString &selectedDevice, const QString &request)
    {
        direction = selectedDirection;
        type = selectedType;
        device = selectedDevice;
        correlation = request.trimmed();
        invalidate();
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const auto index = sourceModel()->index(row, 0, parent);
        return (direction.isEmpty() || index.data(TrafficLogModel::DirectionRole).toString() == direction) &&
               (type.isEmpty() || index.data(TrafficLogModel::TypeRole).toString() == type) &&
               (device.isEmpty() || index.data(TrafficLogModel::DeviceRole).toString() == device) &&
               (correlation.isEmpty() ||
                index.data(TrafficLogModel::CorrelationRole).toString().contains(correlation, Qt::CaseInsensitive));
    }

private:
    QString direction, type, device, correlation;
};
}

TrafficLogPanel::TrafficLogPanel(TcpServer *server, QWidget *parent)
    : QWidget(parent), model(new TrafficLogModel(server, this)), table(new QTableView(this)),
      detail(new QPlainTextEdit(this)), pause(new QCheckBox(tr("暂停滚动"), this)),
      exportButton(new QPushButton(tr("导出选中报文…"), this)), scrollTimer(new QTimer(this))
{
    auto *proxy = new TrafficFilter(this);
    proxy->setSourceModel(model);
    table->setModel(proxy);
    table->setObjectName(QStringLiteral("trafficTable"));
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 121);
    table->setColumnWidth(1, 55);
    table->setColumnWidth(2, 60);
    table->setColumnWidth(3, 112);
    table->setColumnWidth(4, 65);
    table->setColumnWidth(5, 155);
    detail->setObjectName(QStringLiteral("trafficDetail"));
    detail->setReadOnly(true);
    detail->setPlaceholderText(tr("选中报文查看脱敏 JSON 和错误原因。"));
    detail->setLineWrapMode(QPlainTextEdit::NoWrap);
    detail->setMinimumHeight(80);
    pause->setObjectName(QStringLiteral("pauseTrafficScroll"));
    pause->setToolTip(tr("暂停自动跟随，后台仍继续记录新的报文。"));
    exportButton->setObjectName(QStringLiteral("exportTraffic"));
    exportButton->setEnabled(false);

    auto *direction = new QComboBox(this);
    direction->setObjectName(QStringLiteral("trafficDirection"));
    direction->addItem(tr("全部方向"), QString{});
    direction->addItem(tr("发送"), QStringLiteral("send"));
    direction->addItem(tr("接收"), QStringLiteral("receive"));
    auto *type = new QComboBox(this);
    type->setObjectName(QStringLiteral("trafficType"));
    type->addItem(tr("全部类型"), QString{});
    for (const auto kind : {LockerProtocol::Type::Register, LockerProtocol::Type::RegisterAck,
         LockerProtocol::Type::Heartbeat, LockerProtocol::Type::Snapshot, LockerProtocol::Type::State,
         LockerProtocol::Type::Command, LockerProtocol::Type::Ack, LockerProtocol::Type::Event}) {
        const auto name = LockerProtocol::typeName(kind);
        type->addItem(name, name);
    }
    type->addItem(tr("解析错误"), QStringLiteral("invalid_frame"));
    auto *device = new QComboBox(this);
    device->setObjectName(QStringLiteral("trafficDevice"));
    device->addItem(tr("全部柜机"), QString{});
    for (const auto *id : {"A01", "B01", "C01"})
        device->addItem(QString::fromLatin1(id), QString::fromLatin1(id));
    auto *request = new QLineEdit(this);
    request->setObjectName(QStringLiteral("trafficRequest"));
    request->setPlaceholderText(tr("筛选关联请求 ID"));
    request->setClearButtonEnabled(true);
    request->setMaxLength(36);

    auto *filters = new QHBoxLayout;
    filters->addWidget(direction);
    filters->addWidget(type);
    filters->addWidget(device);
    filters->addWidget(request, 1);
    filters->addWidget(pause);
    filters->addWidget(exportButton);
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(table);
    splitter->addWidget(detail);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(splitter, 1);

    scrollTimer->setSingleShot(true);
    const auto follow = [this] {
        if (!pause->isChecked() && !scrollTimer->isActive())
            scrollTimer->start(0);
    };
    connect(scrollTimer, &QTimer::timeout, this, [this] {
        if (!pause->isChecked())
            table->scrollToBottom();
    });
    const auto filter = [proxy, direction, type, device, request, follow] {
        proxy->setFilters(direction->currentData().toString(), type->currentData().toString(),
                          device->currentData().toString(), request->text());
        follow();
    };
    for (auto *choice : {direction, type, device})
        connect(choice, &QComboBox::currentIndexChanged, this, filter);
    connect(request, &QLineEdit::textChanged, this, filter);
    connect(pause, &QCheckBox::toggled, this, follow);
    connect(proxy, &QAbstractItemModel::rowsInserted, this, follow);
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TrafficLogPanel::updateDetail);
    connect(exportButton, &QPushButton::clicked, this, &TrafficLogPanel::exportSelected);
}

void TrafficLogPanel::updateDetail()
{
    const auto rows = table->selectionModel()->selectedRows();
    exportButton->setEnabled(!rows.isEmpty());
    detail->setPlainText(rows.isEmpty() ? QString{} : rows.last().data(TrafficLogModel::DetailRole).toString());
}

bool TrafficLogPanel::saveSelected(const QString &path, QString &error) const
{
    auto rows = table->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        error = tr("请先选中要导出的报文。");
        return false;
    }
    std::sort(rows.begin(), rows.end(), [](const auto &left, const auto &right) { return left.row() < right.row(); });
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    for (const auto &row : rows) {
        const auto bytes = row.data(TrafficLogModel::DetailRole).toString().toUtf8() + '\n';
        if (file.write(bytes) != bytes.size()) {
            error = file.errorString();
            return false;
        }
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

void TrafficLogPanel::exportSelected()
{
    const auto path = QFileDialog::getSaveFileName(this, tr("导出选中报文"), QStringLiteral("LockerHub-traffic.txt"),
                                                    tr("UTF-8 文本 (*.txt)"));
    if (path.isEmpty())
        return;
    QString error;
    if (!saveSelected(path, error))
        QMessageBox::warning(this, tr("导出失败"), error);
}
