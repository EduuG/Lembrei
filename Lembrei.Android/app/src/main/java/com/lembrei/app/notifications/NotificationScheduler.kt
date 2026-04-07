package com.lembrei.app.notifications

import android.content.Context
import androidx.work.ExistingWorkPolicy
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.workDataOf
import com.lembrei.app.data.REMINDER_TYPE_TEMPORARY
import com.lembrei.app.data.local.TaskEntity
import java.util.concurrent.TimeUnit

class NotificationScheduler(
    private val context: Context
) {
    private companion object {
        const val IMMEDIATE_FALLBACK_DELAY_MS = 1_000L
    }

    private val workManager = WorkManager.getInstance(context)
    private val alarmScheduler = TaskAlarmScheduler(context)

    fun scheduleTaskNotification(task: TaskEntity) {
        val uniqueName = notificationWorkName(task.id)

        if (task.deleted || (task.reminderType == REMINDER_TYPE_TEMPORARY && task.completed)) {
            workManager.cancelUniqueWork(uniqueName)
            alarmScheduler.cancelTaskAlarm(task.id)
            return
        }

        val now = System.currentTimeMillis()
        val rawDelayMillis = task.dueDateEpochMillis - now
        val delayMillis = if (rawDelayMillis <= 0L) {
            // Overdue task: fire immediately unless this exact reminder was already delivered.
            if (DeliveredAlarmTracker.isDelivered(context, task.id)) {
                return
            }
            IMMEDIATE_FALLBACK_DELAY_MS
        } else {
            rawDelayMillis
        }

        if (task.alarmMode) {
            workManager.cancelUniqueWork(uniqueName)
            val scheduled = alarmScheduler.scheduleTaskAlarm(task)
            if (scheduled) {
                return
            }
        }

        alarmScheduler.cancelTaskAlarm(task.id)

        val request = OneTimeWorkRequestBuilder<TaskNotificationWorker>()
            .setInitialDelay(delayMillis, TimeUnit.MILLISECONDS)
            .setInputData(
                workDataOf(
                    TaskNotificationWorker.KEY_TASK_ID to task.id,
                    TaskNotificationWorker.KEY_TASK_TITLE to task.title,
                    TaskNotificationWorker.KEY_SOUND_URI to task.notificationSoundUri
                )
            )
            .build()

        workManager.enqueueUniqueWork(uniqueName, ExistingWorkPolicy.REPLACE, request)
    }

    fun cancelTaskNotification(taskId: String) {
        workManager.cancelUniqueWork(notificationWorkName(taskId))
        alarmScheduler.cancelTaskAlarm(taskId)
    }

    private fun notificationWorkName(taskId: String): String = "notify-$taskId"
}
