package com.lembrei.app.notifications

import android.content.Context
import com.lembrei.app.LembreiApp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import me.leolin.shortcutbadger.ShortcutBadger

object OverdueReminderBadge {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    suspend fun refresh(context: Context) {
        val app = context.applicationContext as? LembreiApp ?: return
        val count = app.database.taskDao().countOverduePending(System.currentTimeMillis())
        runCatching {
            if (count <= 0) {
                ShortcutBadger.removeCount(context.applicationContext)
            } else {
                ShortcutBadger.applyCount(context.applicationContext, count)
            }
        }
    }

    fun refreshAsync(context: Context) {
        scope.launch {
            refresh(context)
        }
    }
}