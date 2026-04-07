package com.lembrei.app.notifications

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import androidx.core.content.ContextCompat

class TaskAlarmReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent?) {
        if (intent?.action != ACTION_RING) {
            return
        }

        val taskId = intent.getStringExtra(EXTRA_TASK_ID) ?: return
        val taskTitle = intent.getStringExtra(EXTRA_TASK_TITLE).orEmpty().ifBlank { "Lembrete" }
        val soundUri = intent.getStringExtra(EXTRA_SOUND_URI)

        DeliveredAlarmTracker.markDelivered(context, taskId)
        OverdueReminderBadge.refreshAsync(context)

        val serviceIntent = Intent(context, TaskAlarmService::class.java).apply {
            action = TaskAlarmService.ACTION_START
            putExtra(EXTRA_TASK_ID, taskId)
            putExtra(EXTRA_TASK_TITLE, taskTitle)
            putExtra(EXTRA_SOUND_URI, soundUri)
        }

        ContextCompat.startForegroundService(context, serviceIntent)
    }

    companion object {
        const val ACTION_RING = "com.lembrei.app.alarm.RING"
        const val EXTRA_TASK_ID = "task_id"
        const val EXTRA_TASK_TITLE = "task_title"
        const val EXTRA_SOUND_URI = "sound_uri"
    }
}
