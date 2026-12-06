#include "../../src/database/DatabaseManager.h"
#include "../../src/database/LockerRepository.h"
#include "../../src/services/LockerService.h"

#include <QRegularExpression>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QDateTime Now = QDateTime::fromString("2026-01-05T12:00:00.000Z", Qt::ISODateWithMs);
const LockerState Free{DoorState::Closed, OccupancyState::Empty, LockerHealth::Normal};

struct Fixture
{
    QTemporaryDir directory;
    LockerService service;
    DatabaseManager db;
    LockerRepository repo{db};

    bool open()
    {
        if (!directory.isValid() || service.cabinets().isEmpty())
            return false;

        QList<LockerUpdate> locks;
        for (const auto &locker : service.cabinets().first().lockers)
            locks.append({locker.id, Free});
        return service.applySnapshot("A01", locks, Now)
            && db.open(directory.filePath("business.sqlite"), service.cabinets());
    }

    bool reachWaitClose(const LockerCommand &command)
    {
        const auto deadline = Now.addSecs(120);
        return repo.beginParcelCommand(command, Now, deadline)
            && repo.setCommandPhase(command, OperationState::Sent, OperationState::Acked,
                                    Now, deadline, {}, true)
            && repo.setCommandPhase(command, OperationState::Acked, OperationState::WaitClose,
                                    Now, deadline);
    }
};
}

class BusinessTest : public QObject
{
    Q_OBJECT

private slots:
    void allocationConditions();
    void releaseRollsBackOnAuditFailure();
    void pickupExpiryAndReplay();
};

void BusinessTest::allocationConditions()
{
    Fixture f;
    QVERIFY(f.open());
    const auto &current = f.service.cabinets().first();
    const auto locker = current.lockers.first();
    QVERIFY(canAllocate(current, locker, {}, {}));

    Cabinet cabinet = current;
    cabinet.connection = ConnectionState::Offline;
    QVERIFY(!canAllocate(cabinet, locker, {}, {}));
    cabinet = current;
    cabinet.snapshotSynchronized = false;
    QVERIFY(!canAllocate(cabinet, locker, {}, {}));

    Locker blocked = locker;
    for (const LockerState &state : {LockerState{}, LockerState{DoorState::Open, OccupancyState::Empty, LockerHealth::Normal},
                                   LockerState{DoorState::Closed, OccupancyState::Occupied, LockerHealth::Normal},
                                   LockerState{DoorState::Closed, OccupancyState::Empty, LockerHealth::Fault}}) {
        blocked.state = state;
        QVERIFY(!canAllocate(current, blocked, {}, {}));
    }
    QVERIFY(!canAllocate(current, locker, {{"active", locker.id, ParcelState::Stored}}, {}));
    QVERIFY(!canAllocate(current, locker, {}, {{"review", locker.id, OperationState::Uncertain}}));
    QVERIFY(canAllocate(current, locker, {{"picked", locker.id, ParcelState::PickedUp}},
                        {{"done", locker.id, OperationState::Succeeded}}));
}

void BusinessTest::releaseRollsBackOnAuditFailure()
{
    Fixture f;
    QVERIFY(f.open());
    const auto &cabinet = f.service.cabinets().first();
    QVERIFY(f.repo.reserveDeposit(cabinet, "A01-01", "P-1", "OP-1", Now));
    QVERIFY(!f.repo.reserveDeposit(cabinet, "A01-01", "P-2", "OP-2", Now));
    QVERIFY(!f.repo.reserveDeposit(cabinet, "A01-02", "P-1", "OP-3", Now));
    QSqlQuery sql(QSqlDatabase::database(f.db.connectionName()));
    QVERIFY(sql.exec("CREATE TRIGGER block_release BEFORE INSERT ON operation_logs "
                     "WHEN NEW.action='RELEASE_RESERVATION' "
                     "BEGIN SELECT RAISE(ABORT,'test write failure'); END"));
    QVERIFY(!f.repo.releaseUnsentReservation("OP-1", "retry", Now));
    QVERIFY(f.repo.errorText().contains("test write failure"));
    QList<ParcelRecord> parcels;
    QList<OperationRecord> operations;
    QList<AuditRecord> audit;
    QVERIFY(f.repo.readParcels(parcels));
    QVERIFY(f.repo.readOperations(operations));
    QVERIFY(f.repo.readAudit(audit));
    QCOMPARE(parcels.size(), 1);
    QCOMPARE(operations.size(), 1);
    QCOMPARE(audit.size(), 1);
    QCOMPARE(parcels.first().parcel.state, ParcelState::PendingDeposit);
    QCOMPARE(operations.first().operation.state, OperationState::Reserved);
    QVERIFY(sql.exec("DROP TRIGGER block_release"));
    QVERIFY(f.repo.releaseUnsentReservation("OP-1", "retry", Now));
    QVERIFY(f.repo.reserveDeposit(cabinet, "A01-01", "P-3", "OP-4", Now));
}

void BusinessTest::pickupExpiryAndReplay()
{
    Fixture f;
    QVERIFY(f.open());
    const LockerCommand deposit{"DEPOSIT-1", "A01", "A01-01", "session-1", "open_door", CommandPurpose::Deposit};
    QVERIFY(f.repo.reserveDeposit(f.service.cabinets().first(), deposit.lockerId, "P-1", deposit.id, Now));
    DepositReceipt rejected;
    QVERIFY(!f.repo.completeDeposit(deposit, Now, rejected));
    QVERIFY(f.reachWaitClose(deposit));
    auto old = deposit;
    old.sessionId = "old-session";
    QVERIFY(!f.repo.completeDeposit(old, Now, rejected));
    QVERIFY(rejected.code.isEmpty());

    DepositReceipt receipt;
    QVERIFY2(f.repo.completeDeposit(deposit, Now, receipt), qPrintable(f.repo.errorText()));
    QVERIFY(QRegularExpression(QStringLiteral("\\A[0-9]{6}\\z")).match(receipt.code).hasMatch());
    QVERIFY(!f.repo.completeDeposit(deposit, Now, rejected));
    QVERIFY(rejected.code.isEmpty());

    const auto expiry = Now.addSecs(72 * 3600);
    std::optional<Parcel> parcel;
    const auto wrong = receipt.code == "000000" ? QStringLiteral("999999") : QStringLiteral("000000");
    QVERIFY(f.repo.findPickup(wrong, Now, parcel));
    QVERIFY(!parcel);
    QVERIFY(f.repo.findPickup(receipt.code, expiry, parcel));
    QVERIFY(!parcel);
    QVERIFY(f.repo.findPickup(receipt.code, expiry.addMSecs(-1), parcel));
    QVERIFY(parcel);
    QCOMPARE(parcel->id, QStringLiteral("P-1"));

    const LockerCommand pickup{"PICKUP-1", "A01", "A01-01", "session-2", "open_door", CommandPurpose::Pickup};
    QVERIFY(f.repo.reservePickup(*parcel, pickup.cabinetId, receipt.code, pickup.id, Now));
    QVERIFY(!f.repo.reservePickup(*parcel, pickup.cabinetId, receipt.code, "PICKUP-2", Now));
    QVERIFY(f.reachWaitClose(pickup));
    QVERIFY(f.repo.completePickup(pickup, Now));
    QVERIFY(!f.repo.completePickup(pickup, Now));
    QVERIFY(f.repo.findPickup(receipt.code, Now, parcel));
    QVERIFY(!parcel);
    QList<AuditRecord> audit;
    QVERIFY(f.repo.readAudit(audit));
    QCOMPARE(std::count_if(audit.cbegin(), audit.cend(), [](const AuditRecord &entry) {
        return entry.action == "DEPOSIT_COMPLETED" || entry.action == "PICKUP_COMPLETED";
    }), 2);
}

QTEST_GUILESS_MAIN(BusinessTest)
#include "BusinessTest.moc"
