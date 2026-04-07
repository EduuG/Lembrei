#pragma once

#include "task.h"
#include <QList>
#include <QString>

class SyncService {
public:
    explicit SyncService(QString baseUrl = "http://127.0.0.1:5041");
    void setBaseUrl(QString baseUrl);
    QString baseUrl() const;

    bool fetchServerTasks(QList<Task> &tasksOut, QString &errorOut) const;
    bool sync(const QList<Task> &localTasks, QList<Task> &mergedTasksOut, QString &errorOut) const;
    bool upsertTask(const Task &task, Task &serverTaskOut, QString &errorOut) const;

private:
    QString m_baseUrl;

    static Task fromJson(const class QJsonObject &obj);
    static class QJsonObject toJson(const Task &task);
};
