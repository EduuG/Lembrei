#pragma once

#include <QDateTime>
#include <QString>

struct Task {
    QString id;
    QString title;
    qint64 dueDateEpochMillis = 0;
    qint64 updatedAtEpochMillis = 0;
    bool deleted = false;
    QString reminderType = "TEMPORARY";
    QString weekdaysCsv;
    int timeHour = -1;
    int timeMinute = -1;
    bool completed = false;
    qint64 completedForEpochDay = -1;
    bool dirty = false;
    QString notificationSoundUri;
    qint64 lastNotifiedEpochMillis = 0;
    bool alarmMode = false;
};

inline qint64 currentEpochMillis() {
    return QDateTime::currentDateTimeUtc().toMSecsSinceEpoch();
}
