#pragma once

#include <QJsonArray>
#include <QList>
#include <QLockFile>
#include <QString>

struct SimCabinet {
    QString id;
    QString name;
    QJsonArray lockers;
};

enum class DepositAction { Put, Close };

class SnapshotStore
{
public:
    explicit SnapshotStore(const QString &path);
    const QList<SimCabinet> &cabinets() const { return current; }
    QString filePath() const { return path; }
    QString loadError() const { return startupError; }
    bool isReady() const { return startupError.isEmpty(); }
    bool canReset() const { return owner.isLocked() && defaults.size() == 3; }
    bool update(int cabinet, int locker, const QString &door, const QString &occupancy,
                const QString &health, QString &error);
    bool saveCommandDoor(int cabinet, int locker, const QString &door, const QString &requestId,
                         bool deposit, QString &error);
    bool canApplyDeposit(int cabinet, int locker, DepositAction action) const;
    bool applyDeposit(int cabinet, int locker, DepositAction action, QString &error);
    bool reset(QString &error);

private:
    bool writeLocker(int cabinet, int locker, const QJsonObject &row, QString &error);
    bool restore(QString &error);
    bool save(const QList<SimCabinet> &next, QString &error);

    const QString path;
    QLockFile owner;
    QList<SimCabinet> defaults;
    QList<SimCabinet> current;
    QString startupError;
};
