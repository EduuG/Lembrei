#include "taskrepository.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QSet>
#include <QUuid>
#include <QVariant>

TaskRepository::TaskRepository() {
    m_db = QSqlDatabase::addDatabase("QSQLITE", "lembrei_connection");
}

TaskRepository::~TaskRepository() {
    if (m_db.isOpen()) {
        m_db.close();
    }
}

bool TaskRepository::open() {
    const QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(baseDir);

    m_db.setDatabaseName(baseDir + "/lembrei_desktop.db");

    if (!m_db.open()) {
        m_lastError = m_db.lastError().text();
        return false;
    }

    return ensureSchema();
}

QString TaskRepository::lastError() const {
    return m_lastError;
}

QString TaskRepository::databasePath() const {
    return m_db.databaseName();
}

bool TaskRepository::ensureSchema() {
    QSqlQuery q(m_db);
    const QString sql =
        "CREATE TABLE IF NOT EXISTS tasks ("
        "id TEXT PRIMARY KEY,"
        "title TEXT NOT NULL,"
        "due_date_epoch_millis INTEGER NOT NULL,"
        "updated_at_epoch_millis INTEGER NOT NULL,"
        "deleted INTEGER NOT NULL DEFAULT 0,"
        "reminder_type TEXT NOT NULL DEFAULT 'TEMPORARY',"
        "weekdays_csv TEXT,"
        "time_hour INTEGER,"
        "time_minute INTEGER,"
        "completed INTEGER NOT NULL DEFAULT 0,"
        "completed_for_epoch_day INTEGER,"
        "dirty INTEGER NOT NULL DEFAULT 0,"
        "notification_sound_uri TEXT,"
        "last_notified_epoch_millis INTEGER NOT NULL DEFAULT 0,"
        "alarm_mode INTEGER NOT NULL DEFAULT 0"
        ")";

    if (!q.exec(sql)) {
        m_lastError = q.lastError().text();
        return false;
    }

    QSet<QString> columns;
    QSqlQuery tableInfo(m_db);
    if (tableInfo.exec("PRAGMA table_info(tasks)")) {
        while (tableInfo.next()) {
            columns.insert(tableInfo.value(1).toString());
        }
    }

    auto addColumnIfMissing = [&](const QString &name, const QString &alterSql) {
        if (columns.contains(name)) {
            return true;
        }
        QSqlQuery alter(m_db);
        if (!alter.exec(alterSql)) {
            m_lastError = alter.lastError().text();
            return false;
        }
        columns.insert(name);
        return true;
    };

    if (!addColumnIfMissing("notification_sound_uri",
                            "ALTER TABLE tasks ADD COLUMN notification_sound_uri TEXT")) {
        return false;
    }
    if (!addColumnIfMissing("last_notified_epoch_millis",
                            "ALTER TABLE tasks ADD COLUMN last_notified_epoch_millis INTEGER NOT NULL DEFAULT 0")) {
        return false;
    }
    if (!addColumnIfMissing("alarm_mode",
                            "ALTER TABLE tasks ADD COLUMN alarm_mode INTEGER NOT NULL DEFAULT 0")) {
        return false;
    }

    return true;
}

QList<Task> TaskRepository::loadAll() const {
    QList<Task> tasks;
    QSqlQuery q(m_db);
    if (!q.exec("SELECT * FROM tasks ORDER BY due_date_epoch_millis ASC")) {
        return tasks;
    }

    while (q.next()) {
        tasks.push_back(fromQuery(q));
    }
    return tasks;
}

Task TaskRepository::fromQuery(QSqlQuery &query) const {
    Task task;
    task.id = query.value("id").toString();
    task.title = query.value("title").toString();
    task.dueDateEpochMillis = query.value("due_date_epoch_millis").toLongLong();
    task.updatedAtEpochMillis = query.value("updated_at_epoch_millis").toLongLong();
    task.deleted = query.value("deleted").toInt() == 1;
    task.reminderType = query.value("reminder_type").toString();
    task.weekdaysCsv = query.value("weekdays_csv").toString();
    task.timeHour = query.value("time_hour").isNull() ? -1 : query.value("time_hour").toInt();
    task.timeMinute = query.value("time_minute").isNull() ? -1 : query.value("time_minute").toInt();
    task.completed = query.value("completed").toInt() == 1;
    task.completedForEpochDay = query.value("completed_for_epoch_day").isNull()
                                    ? -1
                                    : query.value("completed_for_epoch_day").toLongLong();
    task.dirty = query.value("dirty").toInt() == 1;
    task.notificationSoundUri = query.value("notification_sound_uri").toString();
    task.lastNotifiedEpochMillis = query.value("last_notified_epoch_millis").toLongLong();
    task.alarmMode = query.value("alarm_mode").toInt() == 1;
    return task;
}

bool TaskRepository::bindAndExec(QSqlQuery &q, const Task &task) const {
    q.bindValue(":id", task.id);
    q.bindValue(":title", task.title);
    q.bindValue(":due", task.dueDateEpochMillis);
    q.bindValue(":updated", task.updatedAtEpochMillis);
    q.bindValue(":deleted", task.deleted ? 1 : 0);
    q.bindValue(":type", task.reminderType);
    q.bindValue(":weekdays", task.weekdaysCsv.isEmpty() ? QVariant(QVariant::String) : task.weekdaysCsv);
    q.bindValue(":hour", task.timeHour >= 0 ? QVariant(task.timeHour) : QVariant(QVariant::Int));
    q.bindValue(":minute", task.timeMinute >= 0 ? QVariant(task.timeMinute) : QVariant(QVariant::Int));
    q.bindValue(":completed", task.completed ? 1 : 0);
    q.bindValue(":completed_day", task.completedForEpochDay >= 0 ? QVariant(task.completedForEpochDay)
                                                                   : QVariant(QVariant::LongLong));
    q.bindValue(":dirty", task.dirty ? 1 : 0);
    q.bindValue(":sound", task.notificationSoundUri.isEmpty() ? QVariant(QVariant::String)
                                                                : task.notificationSoundUri);
    q.bindValue(":last_notified", task.lastNotifiedEpochMillis);
    q.bindValue(":alarm_mode", task.alarmMode ? 1 : 0);
    return q.exec();
}

bool TaskRepository::upsert(const Task &task) {
    QSqlQuery q(m_db);
    q.prepare(
        "INSERT OR REPLACE INTO tasks ("
        "id, title, due_date_epoch_millis, updated_at_epoch_millis, deleted, reminder_type, weekdays_csv,"
        "time_hour, time_minute, completed, completed_for_epoch_day, dirty, notification_sound_uri,"
        "last_notified_epoch_millis, alarm_mode"
        ") VALUES ("
        ":id, :title, :due, :updated, :deleted, :type, :weekdays, :hour, :minute, :completed,"
        ":completed_day, :dirty, :sound, :last_notified, :alarm_mode"
        ")");

    if (!bindAndExec(q, task)) {
        m_lastError = q.lastError().text();
        return false;
    }
    return true;
}

bool TaskRepository::markAllDirty(qint64 updatedAtEpochMillis) {
    QSqlQuery q(m_db);
    q.prepare(
        "UPDATE tasks "
        "SET dirty = 1, updated_at_epoch_millis = CASE "
        "WHEN updated_at_epoch_millis >= :updated THEN updated_at_epoch_millis + 1 "
        "ELSE :updated END"
    );
    q.bindValue(":updated", updatedAtEpochMillis);
    if (!q.exec()) {
        m_lastError = q.lastError().text();
        return false;
    }
    return true;
}

bool TaskRepository::replaceAll(const QList<Task> &tasks) {
    if (!m_db.transaction()) {
        m_lastError = m_db.lastError().text();
        return false;
    }

    QSqlQuery del(m_db);
    if (!del.exec("DELETE FROM tasks")) {
        m_lastError = del.lastError().text();
        m_db.rollback();
        return false;
    }

    for (const Task &task : tasks) {
        if (!upsert(task)) {
            m_db.rollback();
            return false;
        }
    }

    if (!m_db.commit()) {
        m_lastError = m_db.lastError().text();
        return false;
    }

    return true;
}

int TaskRepository::purgeDeletedSyncedOlderThan(qint64 cutoffUpdatedAtEpochMillis) {
    QSqlQuery q(m_db);
    q.prepare(
        "DELETE FROM tasks "
        "WHERE deleted = 1 "
        "AND dirty = 0 "
        "AND updated_at_epoch_millis < :cutoff"
    );
    q.bindValue(":cutoff", cutoffUpdatedAtEpochMillis);

    if (!q.exec()) {
        m_lastError = q.lastError().text();
        return -1;
    }

    return q.numRowsAffected();
}
