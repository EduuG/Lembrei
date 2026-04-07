#include "notificationservice.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QFileInfo>
#include <QFileInfoList>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QThread>
#include <QUrl>

NotificationService::NotificationService(QSystemTrayIcon *trayIcon) : m_tray(trayIcon) {}

bool NotificationService::runCommand(const QString &program, const QStringList &args, int timeoutMs) const {
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(300)) {
        return false;
    }

    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(100);
        return false;
    }

    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

void NotificationService::ensureNotifierReady() const {
    // On swaync setups, notifications may be dropped until daemon is awake.
    if (runCommand("swaync-client", {"-sw", "-c"}, 400)) {
        return;
    }

    QProcess::startDetached("swaync", {});
    // Non-blocking wait: give the daemon a moment to initialize.
    // Using a short synchronous wait here is acceptable since this runs
    // infrequently and 180ms is below human-perceptible threshold.
    // For a fully async approach, the caller chain would need refactoring.
    QThread::msleep(180);
}

void NotificationService::showDesktopNotification(const QString &title, const QString &body,
                                                  const QString &iconName) const {
    ensureNotifierReady();

    const QString appName = QCoreApplication::applicationName().trimmed().isEmpty()
                                ? QStringLiteral("Lembrei")
                                : QCoreApplication::applicationName().trimmed();
    const QString resolvedIcon = iconName.trimmed().isEmpty() ? QStringLiteral("dialog-information")
                                                              : iconName.trimmed();
    const QStringList args = {
        "-a", appName,
        "-u", "critical",
        "-t", "0",
        "-i", resolvedIcon,
        title,
        body
    };

    if (runCommand("notify-send", args, 1500)) {
        return;
    }

    // Retry once after forcing daemon wakeup for sessions that start lazily.
    ensureNotifierReady();
    if (runCommand("notify-send", args, 1500)) {
        return;
    }

    if (m_tray && m_tray->isVisible()) {
        m_tray->showMessage(title, body, QSystemTrayIcon::Information, 0);
    }
}

qint64 NotificationService::currentEpochDay() const {
    return QDate(1970, 1, 1).daysTo(QDate::currentDate());
}

QSet<int> NotificationService::weekdaysFromCsv(const QString &csv) const {
    QSet<int> days;
    const QStringList parts = csv.split(',', Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        bool ok = false;
        const int day = part.trimmed().toInt(&ok);
        if (ok && day >= 1 && day <= 7) {
            days.insert(day);
        }
    }
    return days;
}

bool NotificationService::isCompletedToday(const Task &task) const {
    if (task.reminderType == "FREQUENT") {
        return task.completedForEpochDay == currentEpochDay();
    }
    return task.completed;
}

bool NotificationService::shouldNotify(const Task &task, qint64 now) const {
    if (task.deleted || isCompletedToday(task)) {
        return false;
    }
    if (task.dueDateEpochMillis > now) {
        return false;
    }

    if (task.lastNotifiedEpochMillis >= task.dueDateEpochMillis) {
        return false;
    }

    // Avoid notification spam if timer ticks quickly.
    return (now - task.lastNotifiedEpochMillis) > (60 * 1000);
}

void NotificationService::ensureAudioPlayer() {
    if (!m_audioOutput) {
        m_audioOutput = std::make_unique<QAudioOutput>();
        m_audioOutput->setVolume(1.0f);
    }

    if (!m_mediaPlayer) {
        m_mediaPlayer = std::make_unique<QMediaPlayer>();
        m_mediaPlayer->setAudioOutput(m_audioOutput.get());
    }
}

QString NotificationService::resolveDefaultSoundPath() const {
    const QStringList candidates = {
        "/usr/share/sounds/freedesktop/stereo/complete.oga",
        "/usr/share/sounds/freedesktop/stereo/message.oga",
        "/usr/share/sounds/freedesktop/stereo/dialog-information.oga",
        "/usr/share/sounds/freedesktop/stereo/bell.oga"
    };

    for (const QString &path : candidates) {
        if (QFileInfo::exists(path)) {
            return path;
        }
    }

    return QString();
}

void NotificationService::playNotificationSound(const QString &soundUri) {
    QString path = soundUri.trimmed();
    if (path.isEmpty()) {
        path = resolveDefaultSoundPath();
    }

    if (path.isEmpty() || !QFileInfo::exists(path)) {
        QApplication::beep();
        return;
    }

    ensureAudioPlayer();
    const QUrl source = QUrl::fromLocalFile(path);

    m_mediaPlayer->stop();
    m_mediaPlayer->setSource(source);
    m_mediaPlayer->setPosition(0);
    m_mediaPlayer->play();
}

qint64 NotificationService::computeNextFrequentDue(const Task &task, qint64 now) const {
    QDateTime nowDt = QDateTime::fromMSecsSinceEpoch(now).toLocalTime();
    QSet<int> weekdays = weekdaysFromCsv(task.weekdaysCsv);

    if (task.timeHour < 0 || task.timeMinute < 0 || weekdays.isEmpty()) {
        return now + (24LL * 60 * 60 * 1000);
    }

    for (int i = 0; i < 14; ++i) {
        QDate candidateDate = nowDt.date().addDays(i);
        if (!weekdays.contains(candidateDate.dayOfWeek())) {
            continue;
        }

        QDateTime candidate(candidateDate, QTime(task.timeHour, task.timeMinute));
        if (candidate.toMSecsSinceEpoch() > now) {
            return candidate.toMSecsSinceEpoch();
        }
    }

    return now + (24LL * 60 * 60 * 1000);
}

bool NotificationService::processDueNotifications(QList<Task> &tasksToMutate) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool changed = false;

    for (Task &task : tasksToMutate) {
        if (!shouldNotify(task, now)) {
            continue;
        }

        showDesktopNotification("Lembrei", task.title);
        playNotificationSound(task.notificationSoundUri);

        task.lastNotifiedEpochMillis = now;
        task.dirty = true;
        changed = true;

        // Note: Do NOT advance dueDate here for FREQUENT tasks.
        // The date should only advance when the user completes the task.
        // If we change it here, the task becomes no longer overdue before the user can complete it.
    }

    return changed;
}

void NotificationService::triggerTestNotification(const Task &task) {
    triggerImmediateNotification("Lembrei (Teste)", task.title, task.notificationSoundUri);
}

void NotificationService::triggerImmediateNotification(const QString &title, const QString &message,
                                                       const QString &soundUri,
                                                       const QString &iconName) {
    showDesktopNotification(title, message, iconName);
    playNotificationSound(soundUri);
}

bool NotificationService::triggerActionNotification(const QString &title, const QString &message,
                                                    const QString &soundUri,
                                                    const QString &iconName,
                                                    const QList<QPair<QString, QString>> &actions,
                                                    std::function<void(const QString &)> onAction) {
    if (actions.isEmpty()) {
        triggerImmediateNotification(title, message, soundUri, iconName);
        return false;
    }

    ensureNotifierReady();

    const QString appName = QCoreApplication::applicationName().trimmed().isEmpty()
                                ? QStringLiteral("Lembrei")
                                : QCoreApplication::applicationName().trimmed();
    const QString resolvedIcon = iconName.trimmed().isEmpty() ? QStringLiteral("dialog-information")
                                                              : iconName.trimmed();

    QStringList args = {
        "-a", appName,
        "-u", "critical",
        "-t", "0",
        "-i", resolvedIcon
    };

    for (const auto &action : actions) {
        args << "-A" << (action.first + "=" + action.second);
    }

    args << title << message;

    auto *process = new QProcess(m_tray ? static_cast<QObject *>(m_tray) : static_cast<QObject *>(qApp));
    process->start("notify-send", args);
    if (!process->waitForStarted(500)) {
        process->deleteLater();
        triggerImmediateNotification(title, message, soundUri, iconName);
        return false;
    }

    playNotificationSound(soundUri);

    QObject *context = m_tray ? static_cast<QObject *>(m_tray) : static_cast<QObject *>(qApp);
    QObject::connect(process, &QProcess::finished, context,
                     [process, onAction = std::move(onAction), title, message, soundUri, iconName, this](int exitCode, QProcess::ExitStatus exitStatus) {
        const QString actionName = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
        process->deleteLater();

        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            triggerImmediateNotification(title, message, soundUri, iconName);
            return;
        }

        if (!actionName.isEmpty() && onAction) {
            onAction(actionName);
        }
    });

    return true;
}
