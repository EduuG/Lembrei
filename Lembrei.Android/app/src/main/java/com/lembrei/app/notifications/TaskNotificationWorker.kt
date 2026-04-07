package com.lembrei.app.notifications

import android.content.Context
import androidx.work.CoroutineWorker
import androidx.work.WorkerParameters

class TaskNotificationWorker(
    appContext: Context,
    workerParams: WorkerParameters
) : CoroutineWorker(appContext, workerParams) {

    override suspend fun doWork(): Result {
        val taskId = inputData.getString(KEY_TASK_ID) ?: return Result.failure()
        val title = inputData.getString(KEY_TASK_TITLE) ?: "Lembrete"
        val customSound = inputData.getString(KEY_SOUND_URI)
        val vibrationLevel = UserSettings.getVibrationLevel(applicationContext)

        NotificationCenter.sendImmediateNotification(
            context = applicationContext,
            notificationId = taskId.hashCode(),
            title = "Lembrete",
            message = title,
            customSoundUri = customSound,
            vibrationLevel = vibrationLevel
        )
        DeliveredAlarmTracker.markDelivered(applicationContext, taskId)
        OverdueReminderBadge.refresh(applicationContext)
        return Result.success()
    }

    companion object {
        const val KEY_TASK_ID = "task_id"
        const val KEY_TASK_TITLE = "task_title"
        const val KEY_SOUND_URI = "sound_uri"
    }
}
