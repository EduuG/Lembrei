package com.lembrei.app.notifications

import android.app.AlarmManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import com.lembrei.app.data.local.TaskEntity

class TaskAlarmScheduler(
    private val context: Context
) {
    private companion object {
        const val IMMEDIATE_ALARM_DELAY_MS = 1_000L
    }

    private val alarmManager = context.getSystemService(Context.ALARM_SERVICE) as AlarmManager

    fun scheduleTaskAlarm(task: TaskEntity): Boolean {
        if (task.deleted) {
            cancelTaskAlarm(task.id)
            return false
        }

        val now = System.currentTimeMillis()
        var triggerAtMillis = task.dueDateEpochMillis
        if (triggerAtMillis <= now) {
            // Overdue task: fire immediately unless this alarm already fired.
            if (DeliveredAlarmTracker.isDelivered(context, task.id)) {
                return false
            }
            triggerAtMillis = now + IMMEDIATE_ALARM_DELAY_MS
        } else {
            // Future alarm — clear any previous delivered state so rescheduled tasks fire correctly
            DeliveredAlarmTracker.clearDelivered(context, task.id)
        }

        val pendingIntent = pendingIntentForTask(
            taskId = task.id,
            title = task.title,
            customSoundUri = task.notificationSoundUri
        )

        return runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                alarmManager.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
            } else {
                alarmManager.setExact(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
            }
        }.isSuccess
    }

    fun snoozeTaskAlarm(taskId: String, title: String, customSoundUri: String?, minutes: Int) {
        val triggerAtMillis = System.currentTimeMillis() + minutes.coerceAtLeast(1) * 60_000L
        val pendingIntent = pendingIntentForTask(taskId, title, customSoundUri)

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            alarmManager.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
        } else {
            alarmManager.setExact(AlarmManager.RTC_WAKEUP, triggerAtMillis, pendingIntent)
        }
    }

    fun cancelTaskAlarm(taskId: String) {
        alarmManager.cancel(pendingIntentForTask(taskId, "", null))
    }

    private fun pendingIntentForTask(taskId: String, title: String, customSoundUri: String?): PendingIntent {
        val intent = Intent(context, TaskAlarmReceiver::class.java).apply {
            action = TaskAlarmReceiver.ACTION_RING
            putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
            putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, title)
            putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, customSoundUri)
        }

        return PendingIntent.getBroadcast(
            context,
            taskId.hashCode(),
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
    }
}
