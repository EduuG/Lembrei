#include "syncservice.h"

#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

namespace {
bool hasExplicitOffset(const QString &raw) {
    if (raw.endsWith('Z', Qt::CaseInsensitive)) {
        return true;
    }
    return raw.contains(QRegularExpression("[+-]\\d{2}:\\d{2}$"));
}

qint64 parseEpochMillis(const QJsonValue &value) {
    if (value.isDouble()) {
        return static_cast<qint64>(value.toDouble());
    }
    if (value.isString()) {
        const QString raw = value.toString();
        bool ok = false;
        qint64 numeric = raw.toLongLong(&ok);
        if (ok) {
            return numeric;
        }
        if (hasExplicitOffset(raw)) {
            QDateTime dt = QDateTime::fromString(raw, Qt::ISODateWithMs);
            if (!dt.isValid()) {
                dt = QDateTime::fromString(raw, Qt::ISODate);
            }
            if (dt.isValid()) {
                return dt.toMSecsSinceEpoch();
            }
        } else {
            // Backend can emit ISO without timezone; align with Android logic by treating it as UTC.
            QDateTime dt = QDateTime::fromString(raw, Qt::ISODateWithMs);
            if (!dt.isValid()) {
                dt = QDateTime::fromString(raw, Qt::ISODate);
            }
            if (dt.isValid()) {
                dt.setTimeSpec(Qt::UTC);
                return dt.toMSecsSinceEpoch();
            }
        }
    }
    return 0;
}

QByteArray executeRequest(QNetworkAccessManager &manager, QNetworkRequest &request,
                          const QByteArray &body, QString &errorOut, int timeoutMs = 8000,
                          bool post = true) {
    QEventLoop loop;
    QNetworkReply *reply = post ? manager.post(request, body) : manager.get(request);

    QTimer timer;
    timer.setSingleShot(true);

    QObject::connect(&timer, &QTimer::timeout, [&]() {
        if (reply->isRunning()) {
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    timer.start(timeoutMs);
    loop.exec();

    if (reply->error() != QNetworkReply::NoError) {
        errorOut = reply->errorString();
        reply->deleteLater();
        return QByteArray();
    }

    const QByteArray data = reply->readAll();
    reply->deleteLater();
    return data;
}
} // namespace

SyncService::SyncService(QString baseUrl) : m_baseUrl(std::move(baseUrl)) {}

void SyncService::setBaseUrl(QString baseUrl) {
    m_baseUrl = std::move(baseUrl);
}

QString SyncService::baseUrl() const {
    return m_baseUrl;
}

Task SyncService::fromJson(const QJsonObject &obj) {
    Task t;
    t.id = obj.value("id").toString().trimmed().toLower();
    t.title = obj.value("title").toString();
    t.dueDateEpochMillis = parseEpochMillis(obj.value("dueDate"));
    if (t.dueDateEpochMillis == 0) {
        t.dueDateEpochMillis = parseEpochMillis(obj.value("dueDateEpochMillis"));
    }
    t.updatedAtEpochMillis = parseEpochMillis(obj.value("updatedAt"));
    if (t.updatedAtEpochMillis == 0) {
        t.updatedAtEpochMillis = parseEpochMillis(obj.value("updatedAtEpochMillis"));
    }
    t.deleted = obj.value("deleted").toBool(false);
    t.reminderType = obj.value("reminderType").toString("TEMPORARY");
    t.weekdaysCsv = obj.value("weekdaysCsv").toString();
    if (t.weekdaysCsv.isEmpty()) {
        t.weekdaysCsv = obj.value("weekdays").toString();
    }
    t.timeHour = obj.value("timeHour").isNull() ? -1 : obj.value("timeHour").toInt(-1);
    t.timeMinute = obj.value("timeMinute").isNull() ? -1 : obj.value("timeMinute").toInt(-1);
    t.completed = obj.value("completed").toBool(false);
    t.completedForEpochDay = obj.value("completedForEpochDay").isNull()
                                 ? -1
                                 : static_cast<qint64>(obj.value("completedForEpochDay").toDouble(-1));
    t.dirty = obj.value("dirty").toBool(false);
    t.notificationSoundUri = obj.value("notificationSoundUri").toString();
    t.lastNotifiedEpochMillis = parseEpochMillis(obj.value("lastNotifiedEpochMillis"));
    t.alarmMode = obj.value("alarmMode").toBool(false);
    return t;
}

QJsonObject SyncService::toJson(const Task &task) {
    QJsonObject obj;
    obj["id"] = task.id;
    obj["title"] = task.title;
    obj["dueDate"] = QDateTime::fromMSecsSinceEpoch(task.dueDateEpochMillis, Qt::UTC).toString(Qt::ISODateWithMs);
    obj["updatedAt"] = QDateTime::fromMSecsSinceEpoch(task.updatedAtEpochMillis, Qt::UTC).toString(Qt::ISODateWithMs);
    obj["deleted"] = task.deleted;
    obj["reminderType"] = task.reminderType;
    obj["weekdaysCsv"] = task.weekdaysCsv;
    obj["weekdays"] = task.weekdaysCsv;
    obj["timeHour"] = task.timeHour >= 0 ? QJsonValue(task.timeHour) : QJsonValue();
    obj["timeMinute"] = task.timeMinute >= 0 ? QJsonValue(task.timeMinute) : QJsonValue();
    obj["completed"] = task.completed;
    obj["completedForEpochDay"] = task.completedForEpochDay >= 0 ? QJsonValue(static_cast<double>(task.completedForEpochDay))
                                                                   : QJsonValue();
    obj["dueDateEpochMillis"] = static_cast<double>(task.dueDateEpochMillis);
    obj["updatedAtEpochMillis"] = static_cast<double>(task.updatedAtEpochMillis);
    obj["notificationSoundUri"] = task.notificationSoundUri;
    obj["alarmMode"] = task.alarmMode;
    return obj;
}

bool SyncService::fetchServerTasks(QList<Task> &tasksOut, QString &errorOut) const {
    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl(m_baseUrl + "/tasks"));
    const QByteArray data = executeRequest(manager, request, QByteArray(), errorOut, 8000, false);
    if (!errorOut.isEmpty()) {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isArray()) {
        errorOut = "Resposta invalida de /tasks";
        return false;
    }

    tasksOut.clear();
    for (const QJsonValue &v : doc.array()) {
        if (v.isObject()) {
            tasksOut.push_back(fromJson(v.toObject()));
        }
    }
    return true;
}

bool SyncService::sync(const QList<Task> &localTasks, QList<Task> &mergedTasksOut, QString &errorOut) const {
    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl(m_baseUrl + "/sync"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonArray arr;
    for (const Task &task : localTasks) {
        arr.push_back(toJson(task));
    }

    QJsonObject payload;
    payload["tasks"] = arr;

    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QByteArray data = executeRequest(manager, request, body, errorOut, 10000, true);
    if (!errorOut.isEmpty()) {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(data);
    QJsonArray tasks;
    if (doc.isArray()) {
        tasks = doc.array();
    } else if (doc.isObject()) {
        tasks = doc.object().value("tasks").toArray();
    } else {
        errorOut = "Resposta invalida de /sync";
        return false;
    }

    if (tasks.isEmpty()) {
        errorOut = "Resposta de /sync sem tarefas";
        return false;
    }

    mergedTasksOut.clear();
    for (const QJsonValue &v : tasks) {
        if (v.isObject()) {
            mergedTasksOut.push_back(fromJson(v.toObject()));
        }
    }
    return true;
}

bool SyncService::upsertTask(const Task &task, Task &serverTaskOut, QString &errorOut) const {
    QNetworkAccessManager manager;
    QNetworkRequest request(QUrl(m_baseUrl + "/tasks"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    const QByteArray body = QJsonDocument(toJson(task)).toJson(QJsonDocument::Compact);
    const QByteArray data = executeRequest(manager, request, body, errorOut, 10000, true);
    if (!errorOut.isEmpty()) {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) {
        errorOut = "Resposta invalida de /tasks";
        return false;
    }

    serverTaskOut = fromJson(doc.object());
    return true;
}
