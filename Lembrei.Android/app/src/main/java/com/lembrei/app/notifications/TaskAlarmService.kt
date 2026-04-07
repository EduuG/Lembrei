package com.lembrei.app.notifications

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.media.AudioAttributes
import android.media.MediaPlayer
import android.media.RingtoneManager
import android.net.Uri
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import com.lembrei.app.R
import com.lembrei.app.ui.MainActivity

class TaskAlarmService : Service() {
    private var mediaPlayer: MediaPlayer? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_START -> {
                val taskId = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_ID) ?: return START_NOT_STICKY
                val title = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE).orEmpty().ifBlank { "Lembrete" }
                val customSound = intent.getStringExtra(TaskAlarmReceiver.EXTRA_SOUND_URI)

                startForeground(NOTIFICATION_ID, buildForegroundNotification(taskId, title, customSound))
                startRinging(customSound)
                return START_STICKY
            }

            else -> return START_NOT_STICKY
        }
    }

    override fun onDestroy() {
        stopRinging()
        super.onDestroy()
    }

    private fun startRinging(customSoundUri: String?) {
        stopRinging()
        val alarmUri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM)
            ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION)

        mediaPlayer = MediaPlayer().apply {
            setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_ALARM)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build()
            )
            isLooping = true
            setDataSource(applicationContext, alarmUri)
            prepare()
            start()
        }
    }

    private fun stopRinging() {
        mediaPlayer?.runCatching {
            if (isPlaying) {
                stop()
            }
            reset()
            release()
        }
        mediaPlayer = null
    }

    private fun buildForegroundNotification(taskId: String, taskTitle: String, soundUri: String?): Notification {
        ensureAlarmChannel()

        val fullScreenIntent = PendingIntent.getActivity(
            this,
            taskId.hashCode(),
            Intent(this, TaskAlarmActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
                putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
                putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, taskTitle)
                putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, soundUri)
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val openAppIntent = PendingIntent.getActivity(
            this,
            taskId.hashCode() + 100,
            Intent(this, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val dismissIntent = PendingIntent.getBroadcast(
            this,
            taskId.hashCode() + 1,
            Intent(this, TaskAlarmActionReceiver::class.java).apply {
                action = TaskAlarmActionReceiver.ACTION_DISMISS
                putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
                putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, taskTitle)
                putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, soundUri)
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val snoozeIntent = PendingIntent.getBroadcast(
            this,
            taskId.hashCode() + 2,
            Intent(this, TaskAlarmActionReceiver::class.java).apply {
                action = TaskAlarmActionReceiver.ACTION_SNOOZE_10
                putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
                putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, taskTitle)
                putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, soundUri)
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        return NotificationCompat.Builder(this, ALARM_CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Alarme")
            .setContentText(taskTitle)
            .setCategory(NotificationCompat.CATEGORY_ALARM)
            .setPriority(NotificationCompat.PRIORITY_MAX)
            .setBadgeIconType(NotificationCompat.BADGE_ICON_NONE)
            .setOngoing(true)
            .setAutoCancel(false)
            .setContentIntent(openAppIntent)
            .setFullScreenIntent(fullScreenIntent, true)
            .addAction(0, "Parar", dismissIntent)
            .addAction(0, "Adiar 10 min", snoozeIntent)
            .build()
    }

    private fun ensureAlarmChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) {
            return
        }

        val manager = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val existing = manager.getNotificationChannel(ALARM_CHANNEL_ID)
        if (existing?.canShowBadge() == true) {
            manager.deleteNotificationChannel(ALARM_CHANNEL_ID)
        }

        val channel = NotificationChannel(
            ALARM_CHANNEL_ID,
            "Alarmes",
            NotificationManager.IMPORTANCE_HIGH
        ).apply {
            description = "Alarmes de lembretes importantes"
            lockscreenVisibility = Notification.VISIBILITY_PUBLIC
            setShowBadge(false)
        }

        manager.createNotificationChannel(channel)
    }

    companion object {
        const val ACTION_START = "com.lembrei.app.alarm.START"

        private const val ALARM_CHANNEL_ID = "task_alarm_channel"
        private const val NOTIFICATION_ID = 8101

        fun stop(context: Context) {
            NotificationManagerCompat.from(context).cancel(NOTIFICATION_ID)
            context.stopService(Intent(context, TaskAlarmService::class.java))
        }
    }
}
