#include "ParcelService.h"

#include "CommandTracker.h"
#include "LockerService.h"
#include "../database/LockerRepository.h"

#include <QRegularExpression>
#include <QUuid>

ParcelService::ParcelService(LockerService *lockers, LockerRepository *repository,
                             CommandTracker *commands, QObject *parent)
    : QObject(parent), lockers(lockers), repository(repository), commands(commands)
{
    connect(commands, &CommandTracker::changed, this, &ParcelService::statusChanged);
    connect(commands, &CommandTracker::depositCompleted, this, &ParcelService::depositCompleted);
}

const QList<Cabinet> &ParcelService::cabinets() const
{
    return lockers->cabinets();
}

DepositResult ParcelService::startDeposit(const QString &number, LockerSize requiredSize, const QString &targetCabinet)
{
    const QString parcelId = number.trimmed();
    static const QRegularExpression format(QStringLiteral("\\A[\\p{L}\\p{N}][\\p{L}\\p{N}_.-]{0,47}\\z"));
    if (!format.match(parcelId).hasMatch())
        return {{}, tr("请输入有效的虚构包裹号，使用 1–48 个字母、数字或 . _ -，并以字母或数字开头。")};
    if (requiredSize != LockerSize::Small && requiredSize != LockerSize::Medium && requiredSize != LockerSize::Large)
        return {{}, tr("请选择有效的包裹规格。")};

    bool exists = false;
    if (!repository->parcelExists(parcelId, exists))
        return {{}, tr("无法核对包裹编号：%1").arg(repository->errorText())};
    if (exists)
        return {{}, tr("包裹号已存在，请核对后使用新的虚构包裹号。")};

    QSet<QString> held;
    if (!repository->readAllocationHolds(held))
        return {{}, tr("无法查询格口预留：%1").arg(repository->errorText())};

    const Cabinet *chosenCabinet = nullptr;
    const Locker *chosenLocker = nullptr;
    bool targetFound = targetCabinet.isEmpty();
    bool online = false;
    bool compatible = false;
    bool faulty = false;
    bool reserved = false;
    for (const auto &cabinet : lockers->cabinets()) {
        if (!targetCabinet.isEmpty() && cabinet.id != targetCabinet)
            continue;
        targetFound = true;
        if (cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized)
            continue;
        online = true;

        for (const auto &locker : cabinet.lockers) {
            if (locker.size < requiredSize)
                continue;
            compatible = true;
            faulty |= locker.state.health == LockerHealth::Fault;
            reserved |= held.contains(locker.id);
            if (held.contains(locker.id) || !canAllocate(cabinet, locker, {}, {}))
                continue;
            // 同规格按柜机配置顺序、格口编号顺序选取，避免浪费较大的格口。
            if (!chosenLocker || locker.size < chosenLocker->size) {
                chosenCabinet = &cabinet;
                chosenLocker = &locker;
            }
        }
    }

    if (!targetFound)
        return {{}, tr("指定柜机不存在。")};
    if (!online)
        return {{}, targetCabinet.isEmpty() ? tr("没有在线且已同步的柜机。")
                                            : tr("指定柜机离线或尚未同步。")};
    if (!compatible)
        return {{}, tr("在线柜机中没有满足所需规格的格口。")};
    if (!chosenLocker) {
        QString detail = tr("没有符合要求的可用格口。");
        if (reserved)
            detail += tr("含已预留或待核对格口。");
        if (faulty)
            detail += tr("含故障格口。");
        return {{}, detail};
    }

    const auto cabinetId = chosenCabinet->id;
    const auto lockerId = chosenLocker->id;
    const auto request = QUuid::createUuid();
    if (!repository->reserveDeposit(*chosenCabinet, lockerId, parcelId,
                                    request.toString(QUuid::WithoutBraces), QDateTime::currentDateTimeUtc())) {
        const auto error = repository->errorText();
        if (repository->parcelExists(parcelId, exists) && exists)
            return {{}, tr("包裹号已存在，本次未下发开门命令。")};
        if (repository->readAllocationHolds(held) && held.contains(lockerId))
            return {{}, tr("格口已被其他操作预留，请重新选择或重试。")};
        return {{}, tr("格口预留失败：%1").arg(error)};
    }

    commands->requestDeposit(cabinetId, lockerId, request);
    return {lockerId, {}, request.toString(QUuid::WithoutBraces)};
}

QString ParcelService::depositStatus(const QString &lockerId, const QString &operationId) const
{
    return commands->status(lockerId, operationId);
}
