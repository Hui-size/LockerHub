#include "StatisticsPanel.h"
#include "CsvExport.h"

#include "../database/LockerRepository.h"
#include "../services/LockerService.h"

#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <array>

namespace {
constexpr int Days = 7;
constexpr int SecondsPerHour = 3600;

struct DailyCount
{
    QDate date;
    int deposits = 0;
    int pickups = 0;
};

struct InventoryCount
{
    int known = 0;
    int occupied = 0;
    int offline = 0;
    int unknown = 0;
    int small = 0;
    int medium = 0;
    int large = 0;
    int available = 0;
    bool availabilityKnown = true;

    void add(const InventoryCount &other)
    {
        known += other.known;
        occupied += other.occupied;
        offline += other.offline;
        unknown += other.unknown;
        small += other.small;
        medium += other.medium;
        large += other.large;
        available += other.available;
        availabilityKnown = availabilityKnown && other.availabilityKnown;
    }
};

QString rate(int value, int denominator)
{
    return denominator ? QString::number(100.0 * value / denominator, 'f', 1) + '%' : QStringLiteral("—");
}

QString localTime(const QDateTime &time)
{
    return time.isValid() ? time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString{};
}

void setupTable(QTableWidget *table, const QStringList &headers)
{
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->setWordWrap(false);
}

void replaceRows(QTableWidget *table, const QList<QStringList> &rows)
{
    table->setRowCount(rows.size());
    for (qsizetype row = 0; row < rows.size(); ++row) {
        for (qsizetype column = 0; column < rows.at(row).size(); ++column)
            table->setItem(row, column, new QTableWidgetItem(rows.at(row).at(column)));
    }
}

QList<QStringList> tableRows(const QTableWidget *table)
{
    QStringList header;
    for (int column = 0; column < table->columnCount(); ++column)
        header.append(table->horizontalHeaderItem(column)->text());
    QList<QStringList> rows{header};
    for (int row = 0; row < table->rowCount(); ++row) {
        QStringList fields;
        for (int column = 0; column < table->columnCount(); ++column)
            fields.append(table->item(row, column)->text());
        rows.append(fields);
    }
    return rows;
}
}

class DailyActivityChart final : public QWidget
{
public:
    using QWidget::QWidget;

    void setCounts(const std::array<DailyCount, Days> &data, const QString &empty)
    {
        counts = data;
        emptyText = empty;
        QStringList summary;
        for (const auto &day : counts) {
            summary.append(tr("%1，存件 %2，取件 %3").arg(day.date.toString("M/d"))
                           .arg(day.deposits).arg(day.pickups));
        }
        const auto description = emptyText.isEmpty() ? summary.join(QStringLiteral("。")) : emptyText;
        setAccessibleDescription(description);
        setToolTip(description);
        update();
    }

    QList<QStringList> rows() const
    {
        QList<QStringList> result{{tr("日期（本地）"), tr("存件"), tr("取件")}};
        for (const auto &day : counts)
            result.append({day.date.toString(Qt::ISODate), QString::number(day.deposits), QString::number(day.pickups)});
        return result;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#f4f8fb"));
        const QColor deposit("#08786f");
        const QColor pickup("#285b88");
        painter.setPen(QColor("#17364a"));
        if (!emptyText.isEmpty()) {
            painter.drawText(rect(), Qt::AlignCenter, emptyText);
            return;
        }

        const int lineHeight = painter.fontMetrics().height();
        const int baseline = height() - lineHeight - 6;
        const int plotHeight = qMax(1, baseline - 2 * lineHeight - 6);
        int maximum = 1;
        for (const auto &day : counts)
            maximum = qMax(maximum, qMax(day.deposits, day.pickups));
        painter.fillRect(12, 10, 10, 10, deposit);
        painter.drawText(27, 4, 64, lineHeight + 4, Qt::AlignVCenter, tr("存件"));
        painter.fillRect(88, 10, 10, 10, pickup);
        painter.drawText(103, 4, 64, lineHeight + 4, Qt::AlignVCenter, tr("取件"));
        painter.setPen(QColor("#9aafbd"));
        painter.drawLine(8, baseline, width() - 8, baseline);
        painter.setPen(QColor("#17364a"));
        const int group = (width() - 16) / Days;
        const int barWidth = qMin(32, group / 3);
        for (int index = 0; index < Days; ++index) {
            const auto &day = counts.at(index);
            const int center = 8 + group * index + group / 2;
            const auto draw = [&](int x, int value, const QColor &color) {
                if (!value)
                    return;
                const int bar = qMax(1, qRound(double(value) * plotHeight / maximum));
                painter.fillRect(x, baseline - bar, barWidth, bar, color);
                painter.drawText(x + barWidth / 2 - 25, baseline - bar - lineHeight, 50, lineHeight,
                                 Qt::AlignCenter, QString::number(value));
            };
            draw(center - barWidth - 4, day.deposits, deposit);
            draw(center + 4, day.pickups, pickup);
            painter.drawText(center - group / 2, baseline + 3, group, lineHeight, Qt::AlignCenter,
                             day.date.toString(QStringLiteral("M/d")));
        }
    }

private:
    std::array<DailyCount, Days> counts{};
    QString emptyText;
};

StatisticsPanel::StatisticsPanel(LockerRepository *repository, LockerService *service, QWidget *parent)
    : QWidget(parent), repository(repository), service(service), inventory(new QTableWidget(this)),
      dwell(new QTableWidget(this)), threshold(new QSpinBox(this)), chart(new DailyActivityChart(this)),
      notice(new QLabel(this)), exportDwell(new QPushButton(tr("导出滞留记录…"), this)),
      activityExport(new QPushButton(tr("导出每日存取件…"), this))
{
    inventory->setObjectName(QStringLiteral("statisticsInventory"));
    dwell->setObjectName(QStringLiteral("statisticsDwell"));
    threshold->setObjectName(QStringLiteral("statisticsThreshold"));
    notice->setObjectName(QStringLiteral("statisticsNotice"));
    chart->setObjectName(QStringLiteral("statisticsActivity"));
    chart->setAccessibleName(tr("近 7 天存取件"));
    chart->setMinimumHeight(108);
    threshold->setRange(1, 720);
    threshold->setValue(48);
    threshold->setSuffix(tr(" 小时"));
    threshold->setAccessibleName(tr("滞留阈值"));
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);

    setupTable(inventory, {tr("柜机"), tr("在线已知"), tr("可用"), tr("可用率"), tr("占用"),
                           tr("占用率"), tr("离线"), tr("未知"), tr("小"), tr("中"), tr("大")});
    inventory->setAccessibleName(tr("格口库存统计"));
    inventory->setFixedHeight(inventory->horizontalHeader()->sizeHint().height()
        + inventory->verticalHeader()->defaultSectionSize() * (service->cabinets().size() + 1) + 4);
    inventory->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setupTable(dwell, {tr("包裹编号"), tr("格口"), tr("入柜时间"), tr("已滞留"), tr("提醒")});
    dwell->setAccessibleName(tr("滞留包裹"));
    dwell->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    dwell->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    dwell->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    dwell->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    dwell->setMinimumHeight(70);

    auto *exportInventory = new QPushButton(tr("导出格口统计…"), this);
    auto *refresh = new QPushButton(tr("刷新"), this);
    auto *inventoryBar = new QHBoxLayout;
    inventoryBar->addWidget(new QLabel(tr("格口统计"), this));
    inventoryBar->addStretch();
    inventoryBar->addWidget(refresh);
    inventoryBar->addWidget(exportInventory);
    auto *scope = new QLabel(tr("两项比率以在线且状态已知的格口为分母。规格数量覆盖全部配置格口。"), this);
    scope->setWordWrap(true);
    auto *activityBar = new QHBoxLayout;
    activityBar->addWidget(new QLabel(tr("近 7 天存取件 · 按本地日期"), this));
    activityBar->addStretch();
    activityBar->addWidget(activityExport);
    auto *dwellBar = new QHBoxLayout;
    auto *thresholdLabel = new QLabel(tr("滞留提醒阈值"), this);
    thresholdLabel->setBuddy(threshold);
    dwellBar->addWidget(thresholdLabel);
    dwellBar->addWidget(threshold);
    dwellBar->addStretch();
    dwellBar->addWidget(exportDwell);

    auto *layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(inventoryBar);
    layout->addWidget(inventory);
    layout->addWidget(scope);
    layout->addLayout(activityBar);
    layout->addWidget(chart);
    layout->addLayout(dwellBar);
    layout->addWidget(dwell, 1);
    layout->addWidget(notice);

    auto *timer = new QTimer(this);
    timer->setInterval(60000);
    timer->start();
    connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) updateActivity(); });
    connect(refresh, &QPushButton::clicked, this, &StatisticsPanel::reload);
    connect(threshold, &QSpinBox::valueChanged, this, &StatisticsPanel::updateActivity);
    connect(service, &LockerService::cabinetChanged, this, [this] { if (isVisible()) updateInventory(); });
    connect(exportInventory, &QPushButton::clicked, this, &StatisticsPanel::exportStatistics);
    connect(activityExport, &QPushButton::clicked, this, [this] {
        CsvExport::prompt(this, QStringLiteral("LockerHub-每日存取件.csv"), chart->rows());
    });
    connect(exportDwell, &QPushButton::clicked, this, [this] {
        CsvExport::prompt(this, QStringLiteral("LockerHub-滞留记录.csv"), tableRows(dwell));
    });
}

void StatisticsPanel::reload()
{
    updateInventory();
    updateActivity();
}

void StatisticsPanel::updateInventory()
{
    const auto row = [](const QString &name, const InventoryCount &c) -> QStringList {
        return {name, QString::number(c.known),
                c.known && c.availabilityKnown ? QString::number(c.available) : QStringLiteral("—"),
                c.availabilityKnown ? rate(c.available, c.known) : QStringLiteral("—"),
                QString::number(c.occupied), rate(c.occupied, c.known), QString::number(c.offline),
                QString::number(c.unknown), QString::number(c.small), QString::number(c.medium),
                QString::number(c.large)};
    };
    QList<QStringList> rows;
    InventoryCount total;
    for (const auto &cabinet : service->cabinets()) {
        InventoryCount count;
        for (const auto &locker : cabinet.lockers) {
            switch (locker.size) {
            case LockerSize::Small: ++count.small; break;
            case LockerSize::Medium: ++count.medium; break;
            case LockerSize::Large: ++count.large; break;
            }
            if (cabinet.connection == ConnectionState::Offline) {
                ++count.offline;
            } else if (!cabinet.snapshotSynchronized || cabinet.connection != ConnectionState::Online ||
                       locker.state.door == DoorState::Unknown || locker.state.occupancy == OccupancyState::Unknown ||
                       locker.state.health == LockerHealth::Unknown) {
                ++count.unknown;
            } else {
                ++count.known;
                if (locker.state.occupancy == OccupancyState::Occupied)
                    ++count.occupied;
            }
        }
        const auto available = service->availableCount(cabinet);
        count.availabilityKnown = !count.known || available.has_value();
        count.available = available.value_or(0);
        total.add(count);
        rows.append(row(cabinet.id, count));
    }
    rows.prepend(row(tr("合计"), total));
    replaceRows(inventory, rows);
}

void StatisticsPanel::updateActivity()
{
    const auto now = QDateTime::currentDateTime();
    const auto start = now.date().addDays(1 - Days);
    std::array<DailyCount, Days> counts;
    for (int index = 0; index < Days; ++index)
        counts.at(index) = {start.addDays(index)};

    QList<StatisticsParcel> parcels;
    const bool loaded = repository && repository->readStatisticsParcels(start.startOfDay(), parcels);
    const auto cutoff = now.addSecs(-threshold->value() * SecondsPerHour);
    QList<QStringList> reminders;
    bool hasActivity = false;
    for (const auto &parcel : parcels) {
        const auto count = [&](const QDateTime &time, int DailyCount::*member) {
            if (!time.isValid() || time > now)
                return;
            const auto index = start.daysTo(time.toLocalTime().date());
            if (index >= 0 && index < Days) {
                ++(counts.at(index).*member);
                hasActivity = true;
            }
        };
        count(parcel.depositedAt, &DailyCount::deposits);
        count(parcel.pickedAt, &DailyCount::pickups);

        const bool expired = parcel.expiresAt.isValid() && parcel.expiresAt <= now;
        if (!parcel.inCabinet || parcel.pickedAt.isValid() || !parcel.depositedAt.isValid() ||
            parcel.depositedAt > now || (!expired && parcel.depositedAt > cutoff))
            continue;
        const auto hours = parcel.depositedAt.secsTo(now) / SecondsPerHour;
        reminders.append({parcel.id, parcel.lockerId, localTime(parcel.depositedAt),
            tr("%1 小时").arg(hours), expired ? tr("取件码已过期，待维护") : tr("达到滞留阈值")});
    }
    replaceRows(dwell, reminders);
    chart->setCounts(counts, !loaded ? tr("无法读取存取件数据") :
                     hasActivity ? QString{} : tr("近 7 天暂无存取件记录"));
    activityExport->setEnabled(loaded);
    exportDwell->setEnabled(loaded && !reminders.isEmpty());
    notice->setText(!loaded ? tr("无法读取包裹记录，请检查数据库后刷新。") :
        reminders.isEmpty() ? tr("暂无达到阈值或取件码已过期的在柜包裹。") :
        tr("共 %1 件。过期包裹继续占用格口，由维护人员处理。").arg(reminders.size()));
}

void StatisticsPanel::exportStatistics()
{
    CsvExport::prompt(this, QStringLiteral("LockerHub-格口统计.csv"), tableRows(inventory));
}
