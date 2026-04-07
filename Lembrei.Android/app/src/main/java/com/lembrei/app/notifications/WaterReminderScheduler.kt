package com.lembrei.app.notifications

import android.content.Context
import androidx.work.ExistingWorkPolicy
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.WorkManager
import java.time.Instant
import java.time.LocalDateTime
import java.time.LocalTime
import java.time.ZoneId
import java.time.temporal.ChronoUnit
import java.util.concurrent.TimeUnit

class WaterReminderScheduler(
    private val context: Context
) {
    private val workManager = WorkManager.getInstance(context)

    fun reschedule() {
        val config = UserSettings.getWaterModeConfig(context)
        if (!config.enabled) {
            cancel()
            return
        }

        val now = System.currentTimeMillis()
        val nextAt = computeNextReminderAt(config, now)
        if (nextAt <= 0L) {
            cancel()
            return
        }

        val delay = (nextAt - now).coerceAtLeast(1_000L)
        val request = OneTimeWorkRequestBuilder<WaterReminderWorker>()
            .setInitialDelay(delay, TimeUnit.MILLISECONDS)
            .build()

        workManager.enqueueUniqueWork(WORK_NAME, ExistingWorkPolicy.REPLACE, request)
    }

    fun cancel() {
        workManager.cancelUniqueWork(WORK_NAME)
    }

    companion object {
        const val WORK_NAME = "water-reminder"

        fun computeNextReminderAt(config: WaterModeConfig, nowMillis: Long): Long {
            if (!config.enabled || config.intervalMinutes <= 0) {
                return -1L
            }

            val startTime = LocalTime.of(config.startHour, config.startMinute)
            val endTime = LocalTime.of(config.endHour, config.endMinute)
            if (!startTime.isBefore(endTime)) {
                return -1L
            }

            val intervalMillis = config.intervalMinutes * 60_000L
            var candidate = nowMillis
            if (config.lastDrinkAtMillis > 0L) {
                candidate = maxOf(candidate, config.lastDrinkAtMillis + intervalMillis)
            }
            if (config.lastReminderAtMillis > 0L) {
                candidate = maxOf(candidate, config.lastReminderAtMillis + intervalMillis)
            }
            candidate = maxOf(candidate, config.snoozedUntilMillis, config.pausedUntilMillis)

            val zone = ZoneId.systemDefault()
            val nowDateTime = Instant.ofEpochMilli(nowMillis).atZone(zone).toLocalDateTime()

            repeat(14) { offset ->
                val date = nowDateTime.toLocalDate().plusDays(offset.toLong())
                val windowStart = LocalDateTime.of(date, startTime).atZone(zone).toInstant().toEpochMilli()
                val windowEnd = LocalDateTime.of(date, endTime).atZone(zone).toInstant().toEpochMilli()

                if (candidate <= windowStart) {
                    return windowStart
                }
                if (candidate in (windowStart + 1) until windowEnd) {
                    return candidate
                }
            }

            return -1L
        }
    }
}