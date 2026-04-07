package com.lembrei.app.notifications

import android.content.Context

/**
 * Tracks which task alarms/notifications have already been delivered so that the periodic
 * sync does not reschedule an alarm that already fired (within the late-delivery tolerance
 * window we allow for alarms that arrived just after their due time).
 *
 * The delivered flag is cleared when a NEW future alarm is scheduled for the same taskId,
 * so that a task rescheduled by the user fires correctly.
 */
object DeliveredAlarmTracker {
    private const val PREFS_NAME = "delivered_alarms"

    fun markDelivered(context: Context, taskId: String) {
        prefs(context).edit().putBoolean(taskId, true).apply()
    }

    fun isDelivered(context: Context, taskId: String): Boolean {
        return prefs(context).getBoolean(taskId, false)
    }

    fun clearDelivered(context: Context, taskId: String) {
        prefs(context).edit().remove(taskId).apply()
    }

    private fun prefs(context: Context) =
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
}
