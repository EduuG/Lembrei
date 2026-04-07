package com.lembrei.app.notifications

import android.content.Context
import androidx.work.CoroutineWorker
import androidx.work.WorkerParameters

class WaterReminderWorker(
    appContext: Context,
    workerParams: WorkerParameters
) : CoroutineWorker(appContext, workerParams) {

    override suspend fun doWork(): Result {
        val config = UserSettings.getWaterModeConfig(applicationContext)
        if (!config.enabled) {
            WaterReminderScheduler(applicationContext).cancel()
            return Result.success()
        }

        val now = System.currentTimeMillis()
        val nextAt = WaterReminderScheduler.computeNextReminderAt(config, now)
        if (nextAt <= 0L) {
            WaterReminderScheduler(applicationContext).cancel()
            return Result.success()
        }

        if (nextAt > now + 1_000L) {
            WaterReminderScheduler(applicationContext).reschedule()
            return Result.success()
        }

        UserSettings.recordWaterReminderSent(applicationContext)
        NotificationCenter.sendWaterReminderNotification(
            context = applicationContext,
            vibrationLevel = UserSettings.getVibrationLevel(applicationContext)
        )
        WaterReminderScheduler(applicationContext).reschedule()
        return Result.success()
    }
}