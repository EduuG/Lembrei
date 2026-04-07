package com.lembrei.app.notifications

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent

class WaterActionReceiver : BroadcastReceiver() {

    override fun onReceive(context: Context, intent: Intent?) {
        when (intent?.action) {
            ACTION_DRANK_NOW -> UserSettings.recordWaterDrankNow(context)
            ACTION_SNOOZE_10 -> UserSettings.snoozeWaterMode(context, 10)
            ACTION_PAUSE_1H -> UserSettings.pauseWaterMode(context, 1)
            else -> return
        }

        NotificationCenter.cancelWaterReminderNotification(context)
        WaterReminderScheduler(context).reschedule()
    }

    companion object {
        const val ACTION_DRANK_NOW = "com.lembrei.app.action.WATER_DRANK_NOW"
        const val ACTION_SNOOZE_10 = "com.lembrei.app.action.WATER_SNOOZE_10"
        const val ACTION_PAUSE_1H = "com.lembrei.app.action.WATER_PAUSE_1H"
    }
}