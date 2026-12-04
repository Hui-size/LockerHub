#ifndef LOCKERHUB_DATABASEMANAGER_H
#define LOCKERHUB_DATABASEMANAGER_H

#include "../models/LockerDomain.h"

#include <QSqlDatabase>
#include <QCoreApplication>

class DatabaseManager
{
    Q_DECLARE_TR_FUNCTIONS(DatabaseManager)

public:
    DatabaseManager() = default;
    ~DatabaseManager();
    Q_DISABLE_COPY_MOVE(DatabaseManager)

    static QString defaultDatabasePath();
    bool open(const QString &filePath, const QList<Cabinet> &inventory);
    void close();

    bool isReady() const { return connection.isOpen(); }
    QString connectionName() const { return connection.connectionName(); }
    QString errorText() const { return lastError; }

private:
    bool execute(const QString &statement, const QString &context);
    bool initialize(const QList<Cabinet> &inventory);
    bool migrate();
    bool validateSchema();
    bool seedInventory(const QList<Cabinet> &inventory);
    bool fail(const QString &context, const QString &detail = {});

    QSqlDatabase connection;
    QString lastError;
};

#endif
