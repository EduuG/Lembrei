package com.lembrei.app.notifications

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.media.RingtoneManager
import android.net.Uri
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import com.lembrei.app.R
import com.lembrei.app.ui.MainActivity

object NotificationCenter {

    const val WATER_NOTIFICATION_ID = 7001

    fun ensureReminderChannel(context: Context, vibrationLevel: Int): String {
        // Android NotificationChannel.vibrationPattern only accepts timing (LongArray), not amplitude.
        // Amplitude control is only available via the direct Vibrator API (vibrateNow).
        // We use a single channel with vibration disabled; vibrateNow() handles intensity after notify().
        // Badge count is also disabled at the channel level so the launcher does not show unread
        // notification count instead of the overdue-reminder count managed by OverdueReminderBadge.
        val channelId = DEFAULT_CHANNEL_ID
        val manager = context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val existing = manager.getNotificationChannel(channelId)

        if (existing?.canShowBadge() == true) {
            manager.deleteNotificationChannel(channelId)
        }

        if (manager.getNotificationChannel(channelId) == null) {
            val channel = NotificationChannel(
                channelId,
                context.getString(R.string.notification_channel_name),
                NotificationManager.IMPORTANCE_HIGH
            ).apply {
                description = context.getString(R.string.notification_channel_description)
                enableVibration(false)
                setShowBadge(false)
            }
            manager.createNotificationChannel(channel)
        }

        return channelId
    }

    fun sendImmediateNotification(
        context: Context,
        notificationId: Int,
        title: String,
        message: String,
        customSoundUri: String?,
        vibrationLevel: Int
    ) {
        val channelId = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            ensureReminderChannel(context, vibrationLevel)
        } else {
            DEFAULT_CHANNEL_ID
        }

        val soundUri = customSoundUri?.let(Uri::parse)
            ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION)
        val openAppIntent = openMainAppPendingIntent(context, notificationId)

        val builder = NotificationCompat.Builder(context, channelId)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(title)
            .setContentText(message)
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setCategory(NotificationCompat.CATEGORY_REMINDER)
            .setBadgeIconType(NotificationCompat.BADGE_ICON_NONE)
            .setContentIntent(openAppIntent)
            .setSound(soundUri)

        NotificationManagerCompat.from(context).notify(notificationId, builder.build())

        // Vibrator API is the only way to control amplitude; channel vibration only supports timing.
        if (vibrationLevel > 0) {
            vibrateNow(context, vibrationLevel)
        }
    }

    fun sendWaterReminderNotification(context: Context, vibrationLevel: Int) {
        val channelId = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            ensureReminderChannel(context, vibrationLevel)
        } else {
            DEFAULT_CHANNEL_ID
        }
        val openAppIntent = openMainAppPendingIntent(context, WATER_NOTIFICATION_ID)

        val drankIntent = PendingIntent.getBroadcast(
            context,
            101,
            Intent(context, WaterActionReceiver::class.java).setAction(WaterActionReceiver.ACTION_DRANK_NOW),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val snoozeIntent = PendingIntent.getBroadcast(
            context,
            102,
            Intent(context, WaterActionReceiver::class.java).setAction(WaterActionReceiver.ACTION_SNOOZE_10),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val pauseIntent = PendingIntent.getBroadcast(
            context,
            103,
            Intent(context, WaterActionReceiver::class.java).setAction(WaterActionReceiver.ACTION_PAUSE_1H),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val builder = NotificationCompat.Builder(context, channelId)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Water Mode")
            .setContentText("Hora de beber água.")
            .setAutoCancel(true)
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setCategory(NotificationCompat.CATEGORY_REMINDER)
            .setBadgeIconType(NotificationCompat.BADGE_ICON_NONE)
            .setContentIntent(openAppIntent)
            .setSound(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION))
            .addAction(0, "Bebi agora", drankIntent)
            .addAction(0, "Adiar 10 min", snoozeIntent)
            .addAction(0, "Pausar 1 h", pauseIntent)

        NotificationManagerCompat.from(context).notify(WATER_NOTIFICATION_ID, builder.build())

        if (vibrationLevel > 0) {
            vibrateNow(context, vibrationLevel)
        }
    }

    fun cancelWaterReminderNotification(context: Context) {
        NotificationManagerCompat.from(context).cancel(WATER_NOTIFICATION_ID)
    }

    fun vibrationPatternForLevel(level: Int): LongArray {
        return when (level.coerceIn(0, 3)) {
            0 -> longArrayOf(0L)
            1 -> longArrayOf(0L, 90L)
            2 -> longArrayOf(0L, 170L, 90L, 170L)
            else -> longArrayOf(0L, 300L, 110L, 380L, 110L, 450L)
        }
    }

    fun vibrationAmplitudesForLevel(level: Int): IntArray {
        return when (level.coerceIn(0, 3)) {
            0 -> intArrayOf(0)
            1 -> intArrayOf(0, 90)
            2 -> intArrayOf(0, 170, 0, 170)
            else -> intArrayOf(0, 255, 0, 255, 0, 255)
        }
    }

    fun vibrateNow(context: Context, level: Int) {
        val safeLevel = level.coerceIn(0, 3)
        val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val manager = context.getSystemService(VibratorManager::class.java)
            manager?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }

        if (vibrator == null || !vibrator.hasVibrator()) {
            return
        }

        if (safeLevel == 0) {
            vibrator.cancel()
            return
        }

        val timings = vibrationPatternForLevel(safeLevel)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            if (vibrator.hasAmplitudeControl()) {
                vibrator.vibrate(
                    VibrationEffect.createWaveform(timings, vibrationAmplitudesForLevel(safeLevel), -1)
                )
            } else {
                vibrator.vibrate(VibrationEffect.createWaveform(timings, -1))
            }
        } else {
            @Suppress("DEPRECATION")
            vibrator.vibrate(timings, -1)
        }
    }

    private fun openMainAppPendingIntent(context: Context, requestCode: Int): PendingIntent {
        return PendingIntent.getActivity(
            context,
            requestCode,
            Intent(context, MainActivity::class.java).apply {
                flags = Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
    }

    private const val DEFAULT_CHANNEL_ID = "task_reminders"
}
