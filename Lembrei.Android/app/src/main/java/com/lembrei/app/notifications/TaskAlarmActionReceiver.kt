package com.lembrei.app.notifications

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent

class TaskAlarmActionReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent?) {
        val action = intent?.action ?: return
        val taskId = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_ID) ?: return
        val title = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE).orEmpty().ifBlank { "Lembrete" }
        val soundUri = intent.getStringExtra(TaskAlarmReceiver.EXTRA_SOUND_URI)

        when (action) {
            ACTION_DISMISS -> {
                TaskAlarmService.stop(context)
            }

            ACTION_SNOOZE_10 -> {
                TaskAlarmService.stop(context)
                TaskAlarmScheduler(context).snoozeTaskAlarm(taskId, title, soundUri, 10)
            }
        }
    }

    companion object {
        const val ACTION_DISMISS = "com.lembrei.app.alarm.DISMISS"
        const val ACTION_SNOOZE_10 = "com.lembrei.app.alarm.SNOOZE_10"
    }
}
