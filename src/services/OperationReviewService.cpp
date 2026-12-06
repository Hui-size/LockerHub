#include "OperationReviewService.h"

#include "CommandTracker.h"
#include "DeviceSync.h"
#include "LockerService.h"
#include "../network/TcpServer.h"

#include <QJsonArray>

OperationReviewService::OperationReviewService(TcpServer *server, DeviceSync *sync, CommandTracker *commands, LockerService *lockers,
                                               LockerRepository *repository, QObject *parent)
    : QObject(parent), server(server), lockers(lockers), repository(repository)
{
    connect(commands, &CommandTracker::changed, this, [this] {
        requestOutstanding();
        emit changed();
    });
    connect(lockers, &LockerService::cabinetChanged, this, [this] { emit changed(); });
    connect(sync, &DeviceSync::snapshotApplied, this, &OperationReviewService::requestOutstanding);
    connect(sync, &DeviceSync::snapshotReportApplied, this, &OperationReviewService::receiveSnapshot);
    connect(sync, &DeviceSync::lockerReportApplied, this, [this](const LockerProtocol::Message &message) {
        auto probe = probes.find(message.deviceId);
        if (probe != probes.end() && probe->session == message.sessionId &&
            probe->lockers.remove(message.payload.value("locker_id").toString()))
            emit changed();
    });
    connect(server, &TcpServer::deviceDisconnected, this, [this](const QString &id, const QUuid &session) {
        const auto probe = probes.constFind(id);
        if (probe != probes.cend() && probe->session == session) {
            probes.remove(id);
            emit changed();
        }
    });
    timer.setInterval(250);
    connect(&timer, &QTimer::timeout, this, [this] {
        bool expired = false;
        for (auto &probe : probes) {
            if (!probe.expired && probe.deadline.hasExpired()) {
                probe.expired = true;
                probe.lockers.clear();
                expired = true;
            }
        }
        if (expired)
            emit changed();
    });
    timer.start();
}

bool OperationReviewService::records(QList<UncertainOperation> &out, QString &error)
{
    if (repository->readUncertainOperations(out))
        return true;
    error = repository->errorText();
    return false;
}

bool OperationReviewService::requestSnapshot(const QString &cabinet, QString &error)
{
    const auto session = server->deviceSession(cabinet);
    if (!server->canControl(cabinet, session)) {
        error = tr("柜机离线或尚未完成同步。");
        return false;
    }
    const auto request = QUuid::createUuid();
    if (!server->sendCommand(cabinet, session, request, {{"action","request_snapshot"},
        {"purpose","maintenance"},{"params",QJsonObject{}}})) {
        error = tr("无法发送快照请求。");
        return false;
    }
    probes.insert(cabinet, {session, request, QDateTime::currentDateTimeUtc(),
                            QDeadlineTimer(5000, Qt::PreciseTimer), {}});
    emit changed();
    return true;
}

void OperationReviewService::requestOutstanding()
{
    QList<UncertainOperation> rows;
    QString error;
    if (!records(rows, error))
        return;
    for (const auto &row : rows) {
        const auto session = server->deviceSession(row.cabinet);
        if (!server->canControl(row.cabinet, session))
            continue;
        const auto probe = probes.constFind(row.cabinet);
        if (probe == probes.cend() || probe->session != session || probe->requestedAt < row.updatedAt)
            requestSnapshot(row.cabinet, error);
    }
}

void OperationReviewService::receiveSnapshot(const LockerProtocol::Message &message)
{
    auto probe = probes.find(message.deviceId);
    if (probe == probes.end() || probe->session != message.sessionId || probe->deadline.hasExpired())
        return;
    if (probe->received) {
        probe->lockers.clear();
        emit changed();
        return;
    }
    if (message.requestId != probe->request)
        return;
    for (const auto &value : message.payload.value("lockers").toArray()) {
        const auto row = value.toObject();
        probe->lockers.insert(row.value("locker_id").toString(), row);
    }
    probe->received = true;
    probe->deadline.setRemainingTime(30000, Qt::PreciseTimer);
    emit changed();
}

ReviewDecision OperationReviewService::classify(const UncertainOperation &entry, const QJsonObject &row) const
{
    const auto door = row.value("door").toString();
    const auto occupancy = row.value("occupancy").toString();
    const auto marker = QUuid(row.value("active_request_id").toString());
    const auto original = QUuid(entry.request);
    const bool related = !original.isNull() && original == marker;
    if (row.value("health").toString() != "NORMAL")
        return ReviewDecision::Keep;
    if (entry.kind == "MAINTENANCE") {
        const bool targetMatches = (entry.action == "open_door" && door == "OPEN") ||
                                   (entry.action == "close_door" && door == "CLOSED");
        return related && targetMatches ? ReviewDecision::Succeed : ReviewDecision::Keep;
    }
    if ((entry.kind != "DEPOSIT" && entry.kind != "PICKUP") ||
        door != "CLOSED" || (occupancy != "EMPTY" && occupancy != "OCCUPIED"))
        return ReviewDecision::Keep;

    const bool deposit = entry.kind == "DEPOSIT";
    const bool completed = occupancy == (deposit ? "OCCUPIED" : "EMPTY");
    if (related)
        return completed ? ReviewDecision::Succeed : ReviewDecision::Fail;
    if (entry.request.isEmpty() && !completed)
        return ReviewDecision::Fail;
    return ReviewDecision::Keep;
}

bool OperationReviewService::evidence(const UncertainOperation &entry, ReviewDecision &decision,
                                      QString &description) const
{
    decision = ReviewDecision::Keep;
    const auto probe = probes.constFind(entry.cabinet);
    if (probe == probes.cend() || !server->canControl(entry.cabinet, probe->session)) {
        description = tr("等待柜机同步或请求最新快照。");
        return false;
    }
    if (!probe->received && !probe->deadline.hasExpired()) {
        description = tr("正在等待与请求匹配的全量快照。");
        return false;
    }
    if (probe->deadline.hasExpired() || probe->requestedAt < entry.updatedAt || !probe->lockers.contains(entry.locker)) {
        description = tr("快照不可用、已过期或格口状态已变化，请重新获取。");
        return false;
    }
    const auto row = probe->lockers.value(entry.locker);
    decision = classify(entry, row);
    const auto marker = row.value("active_request_id").toString();
    description = tr("门 %1， 占用 %2， 健康 %3， 最近操作 %4")
        .arg(row.value("door").toString(), row.value("occupancy").toString(),
             row.value("health").toString(), marker.isEmpty() ? tr("无") : marker);
    return true;
}

bool OperationReviewService::apply(const UncertainOperation &entry, ReviewDecision decision,
                                   const QString &reason, DepositReceipt &receipt, QString &error)
{
    receipt = {};
    ReviewDecision advised;
    QString facts;
    if (reason.trimmed().isEmpty()) {
        error = tr("请填写核对理由。");
        return false;
    }
    if (!evidence(entry, advised, facts)) {
        error = facts;
        return false;
    }
    if (decision != ReviewDecision::Keep && decision != advised) {
        error = tr("设备证据不足以支持该处理结果。");
        return false;
    }
    const auto &probe = probes[entry.cabinet];
    const auto detail = tr("%1 | 快照请求 %2 | 会话 %3 | 理由：%4")
        .arg(facts, probe.request.toString(QUuid::WithoutBraces),
             probe.session.toString(QUuid::WithoutBraces), reason.trimmed().left(500));
    if (!repository->resolveUncertain(entry, decision, detail, receipt)) {
        error = repository->errorText();
        return false;
    }
    if (decision != ReviewDecision::Keep)
        emit settled(entry.cabinet, entry.locker, entry.id);
    emit changed();
    return true;
}

bool OperationReviewService::canUnlockMaintenance(const UncertainOperation &entry, QString &description) const
{
    if (entry.kind != "MAINTENANCE" || !entry.parcel.isEmpty()) {
        description = tr("此操作不属于待核对的维护锁定。");
        return false;
    }
    for (const auto &cabinet : lockers->cabinets()) {
        if (cabinet.id != entry.cabinet)
            continue;
        for (const auto &locker : cabinet.lockers) {
            if (locker.id != entry.locker)
                continue;
            if (cabinet.connection == ConnectionState::Online && cabinet.snapshotSynchronized) {
                if (locker.state.door == DoorState::Open || locker.state.occupancy == OccupancyState::Occupied) {
                    description = tr("设备报告柜门开启或格口占用，请先现场关门并清空。");
                    return false;
                }
                if (locker.state.door == DoorState::Closed && locker.state.occupancy == OccupancyState::Empty) {
                    description = tr("在线设备报告柜门已关闭、格口为空。");
                    return true;
                }
            }
            description = tr("当前没有可验证的设备状态。请到现场确认柜门已关闭且格口为空。");
            return true;
        }
    }
    description = tr("未找到该操作对应的格口。");
    return false;
}

bool OperationReviewService::unlockMaintenance(const UncertainOperation &entry, const QString &reason, QString &error)
{
    if (reason.trimmed().isEmpty()) {
        error = tr("请填写解除维护锁定的理由。");
        return false;
    }
    QString evidence;
    if (!canUnlockMaintenance(entry, evidence)) {
        error = evidence;
        return false;
    }
    const auto detail = tr("人工确认柜门已关闭、格口为空 | %1 | 理由：%2")
        .arg(evidence, reason.trimmed().left(500));
    DepositReceipt unused;
    if (!repository->resolveUncertain(entry, ReviewDecision::ReleaseMaintenance, detail, unused)) {
        error = repository->errorText();
        return false;
    }
    emit settled(entry.cabinet, entry.locker, entry.id);
    emit changed();
    return true;
}
