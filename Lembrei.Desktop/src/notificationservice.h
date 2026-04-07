#pragma once

#include "task.h"
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QPair>
#include <QSet>
#include <QSystemTrayIcon>
#include <functional>
#include <memory>

class NotificationService {
public:
    explicit NotificationService(QSystemTrayIcon *trayIcon);

    bool processDueNotifications(QList<Task> &tasksToMutate);
    void triggerTestNotification(const Task &task);
    void triggerImmediateNotification(const QString &title, const QString &message,
                                      const QString &soundUri = QString(),
                                      const QString &iconName = QString());
    bool triggerActionNotification(const QString &title, const QString &message,
                                   const QString &soundUri,
                                   const QString &iconName,
                                   const QList<QPair<QString, QString>> &actions,
                                   std::function<void(const QString &)> onAction);

private:
    bool runCommand(const QString &program, const QStringList &args, int timeoutMs) const;
    void ensureNotifierReady() const;
    void showDesktopNotification(const QString &title, const QString &body,
                                 const QString &iconName = QString()) const;
    qint64 currentEpochDay() const;
    bool isCompletedToday(const Task &task) const;
    bool shouldNotify(const Task &task, qint64 now) const;
    void ensureAudioPlayer();
    QString resolveDefaultSoundPath() const;
    void playNotificationSound(const QString &soundUri);
    qint64 computeNextFrequentDue(const Task &task, qint64 now) const;
    QSet<int> weekdaysFromCsv(const QString &csv) const;

    QSystemTrayIcon *m_tray = nullptr;
    std::unique_ptr<QMediaPlayer> m_mediaPlayer;
    std::unique_ptr<QAudioOutput> m_audioOutput;
};
