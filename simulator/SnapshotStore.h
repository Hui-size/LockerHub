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

enum class ParcelAction { Put, Take, Close };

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
                         const QString &purpose, QString &error);
    bool expireDoor(int cabinet, int locker, bool jammed, QString &error);
    bool canApplyParcelAction(int cabinet, int locker, ParcelAction action) const;
    bool applyParcelAction(int cabinet, int locker, ParcelAction action, QString &error);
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
