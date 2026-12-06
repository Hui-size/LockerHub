#include "OperationsPage.h"
#include "CsvExport.h"
#include "StatisticsPanel.h"

#include "../database/LockerRepository.h"
#include "../services/LockerService.h"

#include <QAbstractTableModel>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>

namespace {
enum Column { Time, ParcelNumber, CabinetId, LockerId, Action, Status, ColumnCount };
constexpr int SortRole = Qt::UserRole + 1;

QString localTime(const QDateTime &value)
{
    return value.isValid() ? value.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString{};
}

QString recordLabel(const QString &code)
{
    static const QHash<QString, QString> labels{
        {"PENDING_DEPOSIT", QStringLiteral("待存件")}, {"STORED", QStringLiteral("在柜")},
        {"PENDING_PICKUP", QStringLiteral("待取件")}, {"PICKED_UP", QStringLiteral("已取件")},
        {"RECONCILE_REQUIRED", QStringLiteral("待核对")}, {"CANCELLED", QStringLiteral("已取消")},
        {"RESERVED", QStringLiteral("已预留")}, {"SENT", QStringLiteral("已发送")},
        {"ACKED", QStringLiteral("已应答")}, {"WAIT_CLOSE", QStringLiteral("等待关门")},
        {"SUCCEEDED", QStringLiteral("成功")}, {"FAILED", QStringLiteral("失败")},
        {"UNCERTAIN", QStringLiteral("待核对")}, {"open_door", QStringLiteral("开门")},
        {"close_door", QStringLiteral("关门")}, {"RESERVE_DEPOSIT", QStringLiteral("存件预留")},
        {"MAINTENANCE_OPEN", QStringLiteral("维护开门")}, {"MAINTENANCE_CLOSE", QStringLiteral("维护关门")},
        {"RESERVE_PICKUP", QStringLiteral("取件预留")}, {"RELEASE_RESERVATION", QStringLiteral("释放预留")},
        {"DEPOSIT_COMPLETED", QStringLiteral("存件完成")}, {"PICKUP_COMPLETED", QStringLiteral("取件完成")},
        {"STARTUP_RECOVERY", QStringLiteral("启动核对")}, {"OCCUPANCY_CONFLICT", QStringLiteral("占用异常")},
        {"DISCARD_REVIEW_PARCEL", QStringLiteral("移除待核对包裹")}, {"MANUAL_REVIEW", QStringLiteral("人工核对")},
        {"MANUAL_MAINTENANCE_UNLOCK", QStringLiteral("手动解除维护锁定")}, {"RELEASED", QStringLiteral("已解锁")}
    };
    return labels.value(code, code);
}

QString displayed(const QString &value)
{
    return value.isEmpty() ? QStringLiteral("—") : value;
}
}

class OperationalTableModel final : public QAbstractTableModel
{
public:
    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows.size(); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }

    const OperationalRecord &record(int row) const { return rows.at(row); }
    void replace(QList<OperationalRecord> records) {
        beginResetModel();
        rows = std::move(records);
        endResetModel();
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        const QStringList names{tr("时间"), tr("包裹编号"), tr("柜机"), tr("格口"), tr("动作"), tr("状态")};
        return names.value(section);
    }

    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || (role != Qt::DisplayRole && role != SortRole))
            return {};
        const auto &entry = record(index.row());
        switch (index.column()) {
        case Time: return role == SortRole ? QVariant(entry.time) : QVariant(displayed(localTime(entry.time)));
        case ParcelNumber: return displayed(entry.parcelId);
        case CabinetId: return displayed(entry.cabinetId);
        case LockerId: return displayed(entry.lockerId);
        case Action: return displayed(recordLabel(entry.action));
        case Status: return displayed(recordLabel(entry.status));
        default: return {};
        }
    }

private:
    QList<OperationalRecord> rows;
};

class OperationalFilterModel final : public QSortFilterProxyModel
{
public:
    explicit OperationalFilterModel(OperationalTableModel *source, QObject *parent)
        : QSortFilterProxyModel(parent), records(source) {
        setSourceModel(source);
        setSortRole(SortRole);
    }

    void setFilters(const QString &cabinet, const QString &status, const QString &parcel,
                    const QDate &start, const QDate &end) {
        cabinetId = cabinet;
        state = status;
        parcelId = parcel;
        from = start;
        to = end;
        invalidate();
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override {
        const auto &entry = records->record(row);
        const auto day = entry.time.toLocalTime().date();
        return (cabinetId.isEmpty() || entry.cabinetId == cabinetId) &&
               (state.isEmpty() || entry.status == state) &&
               (parcelId.isEmpty() || entry.parcelId.contains(parcelId, Qt::CaseInsensitive)) &&
               (!from.isValid() || (day.isValid() && day >= from && day <= to));
    }

private:
    OperationalTableModel *records;
    QString cabinetId, state, parcelId;
    QDate from, to;
};

OperationsPage::OperationsPage(LockerRepository *repository, LockerService *service, QWidget *parent)
    : QWidget(parent), repository(repository), model(new OperationalTableModel(this)),
      proxy(new OperationalFilterModel(model, this)), tabs(new QTabBar(this)),
      panels(new QStackedWidget(this)), statisticsScroll(new QScrollArea(panels)),
      statistics(new StatisticsPanel(repository, service)),
      cabinet(new QComboBox(this)),
      status(new QComboBox(this)), parcel(new QLineEdit(this)), dateFilter(new QCheckBox(tr("日期范围"), this)),
      from(new QDateEdit(QDate::currentDate(), this)), to(new QDateEdit(QDate::currentDate(), this)),
      table(new QTableView(this)), details(new QPushButton(tr("查看详情"), this)),
      exportButton(new QPushButton(tr("导出当前记录…"), this)), notice(new QLabel(this))
{
    tabs->addTab(tr("包裹记录"));
    tabs->addTab(tr("操作审计"));
    tabs->addTab(tr("格口统计"));
    tabs->setObjectName(QStringLiteral("recordTabs"));
    cabinet->setObjectName(QStringLiteral("recordCabinet"));
    status->setObjectName(QStringLiteral("recordStatus"));
    parcel->setObjectName(QStringLiteral("recordParcel"));
    dateFilter->setObjectName(QStringLiteral("recordDateEnabled"));
    from->setObjectName(QStringLiteral("recordDateFrom"));
    to->setObjectName(QStringLiteral("recordDateTo"));
    table->setObjectName(QStringLiteral("recordTable"));
    details->setObjectName(QStringLiteral("recordDetails"));
    notice->setObjectName(QStringLiteral("recordNotice"));
    cabinet->addItem(tr("全部柜机"), QString{});
    for (const auto &item : service->cabinets())
        cabinet->addItem(item.id, item.id);
    parcel->setPlaceholderText(tr("输入包裹编号"));
    parcel->setAccessibleName(tr("包裹编号"));
    parcel->setClearButtonEnabled(true);
    for (auto *date : {from, to}) {
        date->setCalendarPopup(true);
        date->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
        date->setToolTip(tr("按记录时间的本地日期筛选，包含起止日期。"));
    }
    from->setAccessibleName(tr("开始日期"));
    to->setAccessibleName(tr("结束日期"));
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);

    auto *refresh = new QPushButton(tr("刷新"), this);
    refresh->setObjectName(QStringLiteral("recordRefresh"));
    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(cabinet);
    toolbar->addWidget(status);
    toolbar->addWidget(parcel, 1);
    toolbar->addWidget(dateFilter);
    toolbar->addWidget(from);
    toolbar->addWidget(new QLabel(tr("至"), this));
    toolbar->addWidget(to);
    toolbar->addWidget(refresh);

    table->setModel(proxy);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(ParcelNumber, QHeaderView::Stretch);
    table->setSortingEnabled(true);
    table->sortByColumn(Time, Qt::DescendingOrder);

    auto *footer = new QHBoxLayout;
    footer->addWidget(notice, 1);
    footer->addWidget(exportButton);
    footer->addWidget(details);
    auto *records = new QWidget(panels);
    auto *recordLayout = new QVBoxLayout(records);
    recordLayout->setContentsMargins(0, 0, 0, 0);
    recordLayout->addLayout(toolbar);
    recordLayout->addWidget(table, 1);
    recordLayout->addLayout(footer);
    panels->addWidget(records);
    statisticsScroll->setFrameShape(QFrame::NoFrame);
    statisticsScroll->setWidgetResizable(true);
    statisticsScroll->setWidget(statistics);
    panels->addWidget(statisticsScroll);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(panels, 1);

    connect(refresh, &QPushButton::clicked, this, &OperationsPage::reload);
    connect(tabs, &QTabBar::currentChanged, this, &OperationsPage::reload);
    connect(cabinet, &QComboBox::currentIndexChanged, this, &OperationsPage::applyFilters);
    connect(status, &QComboBox::currentIndexChanged, this, &OperationsPage::applyFilters);
    connect(parcel, &QLineEdit::textChanged, this, &OperationsPage::applyFilters);
    connect(dateFilter, &QCheckBox::toggled, this, &OperationsPage::applyFilters);
    connect(from, &QDateEdit::dateChanged, this, &OperationsPage::applyFilters);
    connect(to, &QDateEdit::dateChanged, this, &OperationsPage::applyFilters);
    exportButton->setObjectName(QStringLiteral("recordExport"));
    connect(exportButton, &QPushButton::clicked, this, &OperationsPage::exportRecords);
    connect(details, &QPushButton::clicked, this, &OperationsPage::openDetails);
    connect(table, &QTableView::doubleClicked, this, &OperationsPage::openDetails);
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        details->setEnabled(table->selectionModel()->hasSelection());
    });
    applyFilters();
}

void OperationsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reload();
}

void OperationsPage::reload()
{
    if (tabs->currentIndex() == 2) {
        panels->setCurrentWidget(statisticsScroll);
        statistics->reload();
        return;
    }
    panels->setCurrentIndex(0);
    const bool audit = tabs->currentIndex() == 1;
    QList<OperationalRecord> rows;
    queryError.clear();
    if (!repository)
        queryError = tr("数据库不可用，无法查询记录。");
    else if (!repository->readOperationalRecords(audit, rows))
        queryError = tr("查询失败：%1").arg(repository->errorText());

    const auto selected = status->currentData();
    QSet<QString> states;
    for (const auto &row : rows)
        states.insert(row.status);
    auto ordered = states.values();
    ordered.sort();
    const QSignalBlocker blocker(status);
    status->clear();
    status->addItem(tr("全部状态"), QString{});
    for (const auto &state : ordered)
        status->addItem(recordLabel(state), state);
    status->setCurrentIndex(qMax(0, status->findData(selected)));
    table->setColumnHidden(Action, !audit);
    model->replace(std::move(rows));
    applyFilters();
}

void OperationsPage::applyFilters()
{
    const bool useDates = dateFilter->isChecked();
    from->setEnabled(useDates);
    to->setEnabled(useDates);
    proxy->setFilters(cabinet->currentData().toString(), status->currentData().toString(),
                      parcel->text().trimmed(), useDates ? from->date() : QDate{}, useDates ? to->date() : QDate{});
    details->setEnabled(table->selectionModel()->hasSelection());
    exportButton->setEnabled(queryError.isEmpty() && proxy->rowCount() > 0);
    if (!queryError.isEmpty())
        notice->setText(queryError);
    else if (useDates && from->date() > to->date())
        notice->setText(tr("开始日期不能晚于结束日期。"));
    else if (!model->rowCount())
        notice->setText(tr("暂无记录。"));
    else if (!proxy->rowCount())
        notice->setText(tr("没有符合筛选条件的记录。"));
    else
        notice->setText(tr("显示 %1 条，共 %2 条记录。").arg(proxy->rowCount()).arg(model->rowCount()));
}

void OperationsPage::exportRecords()
{
    const bool audit = tabs->currentIndex() == 1;
    QStringList titles{tr("时间"), tr("包裹编号"), tr("柜机"), tr("格口"), tr("状态")};
    if (audit)
        titles << tr("动作") << tr("关联操作");
    else
        titles << tr("入柜时间") << tr("取件时间");
    QList<QStringList> rows{titles};
    for (int index = 0; index < proxy->rowCount(); ++index) {
        const auto &row = model->record(proxy->mapToSource(proxy->index(index, 0)).row());
        QStringList fields{localTime(row.time), row.parcelId, row.cabinetId, row.lockerId, recordLabel(row.status)};
        if (audit)
            fields << recordLabel(row.action) << row.operationId;
        else
            fields << localTime(row.depositedAt) << localTime(row.pickedAt);
        rows.append(fields);
    }
    CsvExport::prompt(this, audit ? QStringLiteral("LockerHub-操作审计.csv") :
                      QStringLiteral("LockerHub-包裹记录.csv"), rows);
}

void OperationsPage::openDetails()
{
    const auto selected = table->selectionModel()->selectedRows();
    if (selected.isEmpty())
        return;
    const auto &row = model->record(proxy->mapToSource(selected.first()).row());
    QStringList lines{tr("时间：%1").arg(displayed(localTime(row.time))),
        tr("包裹编号：%1").arg(displayed(row.parcelId)), tr("柜机：%1").arg(displayed(row.cabinetId)),
        tr("格口：%1").arg(displayed(row.lockerId)), tr("状态：%1").arg(recordLabel(row.status))};
    if (tabs->currentIndex() == 1) {
        lines << tr("动作：%1").arg(displayed(recordLabel(row.action)))
              << tr("关联操作：%1").arg(displayed(row.operationId)) << tr("说明：%1").arg(displayed(row.detail));
    } else {
        lines << tr("入柜时间：%1").arg(displayed(localTime(row.depositedAt)))
              << tr("取件时间：%1").arg(displayed(localTime(row.pickedAt)));
    }
    QMessageBox dialog(QMessageBox::Information, tr("记录详情"), lines.join('\n'), QMessageBox::Ok, this);
    dialog.setTextFormat(Qt::PlainText);
    dialog.setTextInteractionFlags(Qt::TextSelectableByMouse);
    dialog.exec();
}
