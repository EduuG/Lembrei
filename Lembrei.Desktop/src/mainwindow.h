#pragma once

#include <future>

#include "notificationservice.h"
#include "syncservice.h"
#include "task.h"
#include "taskrepository.h"

#include <QCloseEvent>
#include <QGroupBox>
#include <QLabel>
#include <QList>
#include <QMainWindow>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimeEdit>
#include <QTimer>

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override = default;

    struct WaterModeState {
        bool enabled = false;
        int intervalMinutes = 60;
        int startHour = 8;
        int startMinute = 0;
        int endHour = 22;
        int endMinute = 0;
        QString soundUri;
        qint64 lastReminderEpochMillis = 0;
        qint64 lastDrinkEpochMillis = 0;
        qint64 snoozedUntilEpochMillis = 0;
        qint64 pausedUntilEpochMillis = 0;
    };

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    bool initStorage();
    void initUi();
    void initTray();

    void loadTasks();
    bool persistTask(const Task &task);
    void refreshLists();

    qint64 currentEpochDay() const;
    bool isTaskCompletedForToday(const Task &task) const;
    qint64 computeFirstFrequentDue(const QString &weekdaysCsv, int hour, int minute) const;

    QString selectedTaskId(bool completedList) const;
    QString taskIdAtRow(const QTableWidget *table, int row) const;
    Task *findTaskById(const QString &id);
    void editTaskById(const QString &id);
    void deleteTaskById(const QString &id);
    void completeTaskById(const QString &id);
    void completeTasksByIds(const QStringList &ids);
    void uncompleteTaskById(const QString &id);
    void uncompleteTasksByIds(const QStringList &ids);
    void snoozeTaskToTomorrowById(const QString &id);
    void testTaskById(const QString &id);
    void copyTaskById(const QString &id);
    void copyTasksByIds(const QStringList &ids);

    void openContextMenu(QTableWidget *table, const QPoint &pos, bool withSnooze);
    void onPendingCellClicked(int row, int column);
    void onCompletedCellClicked(int row, int column);
    void onPendingCellDoubleClicked(int row, int column);
    void onCompletedCellDoubleClicked(int row, int column);
    void editTaskFromTableRow(QTableWidget *table, int row);
    void openTrashDialog();
    void openWaterModeDialog();
    void openServerSettingsDialog();

    void addTask();
    void quickAddTask();
    void copySelectedTask();
    void pasteCopiedTask();
    void editSelectedTask();
    void deleteSelectedTask();
    void setServerConnected(bool connected);
    void setServerChecking();
    void scheduleNextNotificationCheck();
    void refreshClipboardUiState();
    void refreshSelectionUiState();
    void updateSummaryStatus();
    void updateTaskFooterStatus();
    void showTransientStatus(const QString &text, int timeoutMs = 3500);
    QStringList selectedTaskIds() const;
    void purgeOldDeletedTasks();
    void requestAutoSync();

    void syncNow(bool showStatus = true);
    void runNotifications();
    bool applyDailyRolloverIfNeeded();
    void runDailyBackup();
    bool backupNow();
    void loadWaterModeSettings();
    void saveWaterModeSettings() const;
    void saveServerSettings(const QString &mode, const QString &customUrl) const;
    void updateWaterModeIndicator(qint64 nextDueEpochMillis);
    void scheduleNextWaterReminder();
    void runWaterReminderCheck();
    QString waterModeIconName() const;
    void markWaterDrankNow();
    void snoozeWaterReminder(int minutes);
    void pauseWaterModeForHours(int hours);
    void buildPomodoroTab();
    void buildVigilanteTab();
    void updatePomodoroUi();
    void onPomodoroTick();
    void startPomodoro();
    void pausePomodoro();
    void resetPomodoro();
    void loadVigilanteSettings();
    void saveVigilanteSettings();
    void loadVigilanteBlacklist();
    bool saveVigilanteBlacklist();
    void refreshVigilanteStatus();
    void updateVigilanteUiState();
    bool syncVigilanteServiceEnabled(bool enabled);
    void updateVigilanteRemainingTime();
    void onVigilanteUsageComputed(int usedMinutes);

    std::future<int> m_vigilanteUsageFuture;

    TaskRepository m_repo;
    SyncService m_sync;

    QSystemTrayIcon *m_tray = nullptr;
    NotificationService *m_notifications = nullptr;
    class QAction *m_waterCountdownAction = nullptr;
    class QAction *m_waterDrankAction = nullptr;
    class QAction *m_waterSnoozeAction = nullptr;
    class QAction *m_waterPauseAction = nullptr;
    class QAction *m_waterSettingsAction = nullptr;

    QList<Task> m_tasks;

    QTableWidget *m_pendingTable = nullptr;
    QTableWidget *m_completedTable = nullptr;
    QTabWidget *m_tabWidget = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_taskStatusLabel = nullptr;
    QLabel *m_connectionDot = nullptr;
    QLabel *m_connectionLabel = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_pasteButton = nullptr;
    class QAction *m_pasteAction = nullptr;

    bool m_hasCopiedTask = false;
    QList<Task> m_copiedTasks;

    QTimer m_syncTimer;
    QTimer m_notificationTimer;
    QTimer m_backupTimer;
    QTimer m_waterTimer;
    QTimer m_waterIndicatorTimer;
    QTimer m_pomodoroTimer;
    QTimer m_vigilanteStatusTimer;
    bool m_autoSyncPending = false;
    bool m_syncInProgress = false;
    bool m_syncRequestedWhileRunning = false;
    bool m_taskDialogOpen = false;
    qint64 m_lastBackupEpochDay = -1;
    qint64 m_lastRolloverEpochDay = -1;
    bool m_trayToggleQueued = false;
    WaterModeState m_waterMode;

    QLabel *m_pomodoroStateLabel = nullptr;
    QLabel *m_pomodoroCountdownLabel = nullptr;
    QLabel *m_pomodoroSessionLabel = nullptr;
    QProgressBar *m_pomodoroProgressBar = nullptr;
    QGroupBox *m_pomodoroSettingsGroup = nullptr;
    QSpinBox *m_pomodoroFocusSpin = nullptr;
    QSpinBox *m_pomodoroBreakSpin = nullptr;
    QPushButton *m_pomodoroStartButton = nullptr;
    QPushButton *m_pomodoroPauseButton = nullptr;
    QPushButton *m_pomodoroResetButton = nullptr;
    bool m_pomodoroRunning = false;
    bool m_pomodoroOnBreak = false;
    int m_pomodoroRemainingSeconds = 25 * 60;
    int m_pomodoroCompletedSessions = 0;

    class QListWidget *m_vigilanteAppsList = nullptr;
    class QCheckBox *m_vigilanteDailyLimitCheck = nullptr;
    class QCheckBox *m_vigilanteNightBlockCheck = nullptr;
    // Indices 0–6 correspond to Mon–Sun (day numbers 1–7 from `date +%u`)
    class QCheckBox *m_vigilanteDayChecks[7] = {};
    class QSpinBox *m_vigilanteLimitSpin = nullptr;
    QTimeEdit *m_vigilanteStartTimeEdit = nullptr;
    QTimeEdit *m_vigilanteEndTimeEdit = nullptr;
    class QCheckBox *m_vigilanteEnabledCheck = nullptr;
    class QGroupBox *m_vigilanteProtectionGroup = nullptr;
    class QGroupBox *m_vigilanteAppsGroup = nullptr;
    class QGroupBox *m_vigilanteStatusBox = nullptr;
    class QLabel *m_vigilanteInfoLabel = nullptr;
    class QLabel *m_vigilanteRemainingTimeLabel = nullptr;
    class QLabel *m_vigilanteUsageInfoLabel = nullptr;
    class QPushButton *m_vigilanteSaveButton = nullptr;
    bool m_vigilanteServiceAvailable = true;

    static constexpr qint64 kDeletedRetentionMillis = 90LL * 24LL * 60LL * 60LL * 1000LL;
};
