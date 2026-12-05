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
    pickupClock.start();
    connect(commands, &CommandTracker::changed, this, &ParcelService::statusChanged);
    connect(commands, &CommandTracker::depositCompleted, this, &ParcelService::depositCompleted);
}

const QList<Cabinet> &ParcelService::cabinets() const
{
    return lockers->cabinets();
}

ParcelRequestResult ParcelService::startDeposit(const QString &number, LockerSize requiredSize, const QString &targetCabinet)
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

    commands->requestParcelDoor(cabinetId, lockerId, request, CommandPurpose::Deposit);
    return {lockerId, {}, request.toString(QUuid::WithoutBraces)};
}

ParcelRequestResult ParcelService::startPickup(const QString &input)
{
    constexpr qint64 WindowMs = 60000;
    constexpr int MaxFailures = 5;
    const auto elapsed = pickupClock.elapsed();
    while (!failedPickups.isEmpty() && elapsed - failedPickups.first() >= WindowMs)
        failedPickups.removeFirst();
    if (failedPickups.size() >= MaxFailures) {
        const auto wait = (WindowMs - (elapsed - failedPickups.first()) + 999) / 1000;
        return {{}, tr("取件验证次数已达上限，请在 %1 秒后重试。").arg(wait)};
    }

    const auto code = input.trimmed();
    static const QRegularExpression format(QStringLiteral("\\A[0-9]{6}\\z"));
    std::optional<Parcel> parcel;
    const auto now = QDateTime::currentDateTimeUtc();
    if (format.match(code).hasMatch() && !repository->findPickup(code, now, parcel))
        return {{}, tr("暂时无法核验取件码，请稍后重试。")};
    if (!parcel) {
        failedPickups.append(elapsed);
        return {{}, tr("取件码无效、已过期或已使用。")};
    }

    for (const auto &cabinet : lockers->cabinets()) {
        for (const auto &locker : cabinet.lockers) {
            if (locker.id != parcel->lockerId)
                continue;
            if (cabinet.connection != ConnectionState::Online || !cabinet.snapshotSynchronized)
                return {{}, tr("取件柜机离线或尚未同步。")};
            if (locker.state.health != LockerHealth::Normal || locker.state.door != DoorState::Closed ||
                locker.state.occupancy != OccupancyState::Occupied)
                return {{}, tr("格口状态异常，暂不能取件。")};

            const auto cabinetId = cabinet.id;
            const auto lockerId = locker.id;
            const auto request = QUuid::createUuid();
            const auto operationId = request.toString(QUuid::WithoutBraces);
            if (!repository->reservePickup(*parcel, cabinetId, code, operationId, QDateTime::currentDateTimeUtc()))
                return {{}, tr("取件预约冲突或状态已变化，请重新核验。")};
            commands->requestParcelDoor(cabinetId, lockerId, request, CommandPurpose::Pickup);
            return {lockerId, {}, operationId};
        }
    }
    return {{}, tr("取件格口不存在。")};
}

QString ParcelService::operationStatus(const QString &lockerId, const QString &operationId) const
{
    return commands->status(lockerId, operationId);
}
