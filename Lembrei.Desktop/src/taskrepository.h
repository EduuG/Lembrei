#pragma once

#include "task.h"
#include <QList>
#include <QSqlDatabase>

class TaskRepository {
public:
    TaskRepository();
    ~TaskRepository();

    bool open();
    QString lastError() const;
    QString databasePath() const;

    QList<Task> loadAll() const;
    bool upsert(const Task &task);
    bool replaceAll(const QList<Task> &tasks);
    bool markAllDirty(qint64 updatedAtEpochMillis);
    int purgeDeletedSyncedOlderThan(qint64 cutoffUpdatedAtEpochMillis);

private:
    bool ensureSchema();
    Task fromQuery(class QSqlQuery &query) const;
    bool bindAndExec(class QSqlQuery &query, const Task &task) const;

    mutable QSqlDatabase m_db;
    QString m_lastError;
};
