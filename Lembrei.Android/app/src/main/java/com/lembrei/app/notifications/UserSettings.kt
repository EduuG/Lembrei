package com.lembrei.app.notifications

import android.content.Context

enum class AppThemeMode {
    SYSTEM,
    LIGHT,
    DARK
}

enum class ServerEnvironment {
    EMULATOR,
    CUSTOM
}

data class ServerConfig(
    val environment: ServerEnvironment,
    val emulatorUrl: String,
    val customUrl: String
) {
    fun resolvedBaseUrl(): String {
        val chosen = when (environment) {
            ServerEnvironment.EMULATOR -> emulatorUrl
            ServerEnvironment.CUSTOM -> customUrl.ifBlank { emulatorUrl }
        }
        return normalizeBaseUrl(chosen)
    }

    companion object {
        private fun normalizeBaseUrl(raw: String): String {
            var value = raw.trim()
            if (value.isEmpty()) {
                value = "http://10.0.2.2:5041"
            }
            if (!value.startsWith("http://") && !value.startsWith("https://")) {
                value = "http://$value"
            }
            if (!value.endsWith('/')) {
                value += "/"
            }
            return value
        }
    }
}

data class WaterModeConfig(
    val enabled: Boolean,
    val intervalMinutes: Int,
    val startHour: Int,
    val startMinute: Int,
    val endHour: Int,
    val endMinute: Int,
    val lastReminderAtMillis: Long,
    val lastDrinkAtMillis: Long,
    val snoozedUntilMillis: Long,
    val pausedUntilMillis: Long
)

object UserSettings {
    private const val PREFS_NAME = "lembrei_settings"
    private const val KEY_THEME_MODE = "theme_mode"
    private const val KEY_VIBRATION_LEVEL = "vibration_level"
    private const val KEY_WATER_ENABLED = "water_enabled"
    private const val KEY_WATER_INTERVAL_MINUTES = "water_interval_minutes"
    private const val KEY_WATER_START_HOUR = "water_start_hour"
    private const val KEY_WATER_START_MINUTE = "water_start_minute"
    private const val KEY_WATER_END_HOUR = "water_end_hour"
    private const val KEY_WATER_END_MINUTE = "water_end_minute"
    private const val KEY_WATER_LAST_REMINDER_AT = "water_last_reminder_at"
    private const val KEY_WATER_LAST_DRINK_AT = "water_last_drink_at"
    private const val KEY_WATER_SNOOZED_UNTIL = "water_snoozed_until"
    private const val KEY_WATER_PAUSED_UNTIL = "water_paused_until"
    private const val KEY_SERVER_ENV = "server_env"
    private const val KEY_SERVER_EMULATOR_URL = "server_emulator_url"
    private const val KEY_SERVER_CUSTOM_URL = "server_custom_url"

    private fun prefs(context: Context) = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    fun getThemeMode(context: Context): AppThemeMode {
        val raw = prefs(context).getString(KEY_THEME_MODE, AppThemeMode.SYSTEM.name)
        return AppThemeMode.entries.firstOrNull { it.name == raw } ?: AppThemeMode.SYSTEM
    }

    fun setThemeMode(context: Context, mode: AppThemeMode) {
        prefs(context).edit().putString(KEY_THEME_MODE, mode.name).apply()
    }

    fun getVibrationLevel(context: Context): Int {
        return prefs(context).getInt(KEY_VIBRATION_LEVEL, 2).coerceIn(0, 3)
    }

    fun setVibrationLevel(context: Context, level: Int) {
        prefs(context).edit().putInt(KEY_VIBRATION_LEVEL, level.coerceIn(0, 3)).apply()
    }

    fun getWaterModeConfig(context: Context): WaterModeConfig {
        val prefs = prefs(context)
        return WaterModeConfig(
            enabled = prefs.getBoolean(KEY_WATER_ENABLED, false),
            intervalMinutes = prefs.getInt(KEY_WATER_INTERVAL_MINUTES, 60).coerceIn(15, 240),
            startHour = prefs.getInt(KEY_WATER_START_HOUR, 8).coerceIn(0, 23),
            startMinute = prefs.getInt(KEY_WATER_START_MINUTE, 0).coerceIn(0, 59),
            endHour = prefs.getInt(KEY_WATER_END_HOUR, 22).coerceIn(0, 23),
            endMinute = prefs.getInt(KEY_WATER_END_MINUTE, 0).coerceIn(0, 59),
            lastReminderAtMillis = prefs.getLong(KEY_WATER_LAST_REMINDER_AT, 0L),
            lastDrinkAtMillis = prefs.getLong(KEY_WATER_LAST_DRINK_AT, 0L),
            snoozedUntilMillis = prefs.getLong(KEY_WATER_SNOOZED_UNTIL, 0L),
            pausedUntilMillis = prefs.getLong(KEY_WATER_PAUSED_UNTIL, 0L)
        )
    }

    fun setWaterModeConfig(context: Context, config: WaterModeConfig) {
        prefs(context).edit()
            .putBoolean(KEY_WATER_ENABLED, config.enabled)
            .putInt(KEY_WATER_INTERVAL_MINUTES, config.intervalMinutes.coerceIn(15, 240))
            .putInt(KEY_WATER_START_HOUR, config.startHour.coerceIn(0, 23))
            .putInt(KEY_WATER_START_MINUTE, config.startMinute.coerceIn(0, 59))
            .putInt(KEY_WATER_END_HOUR, config.endHour.coerceIn(0, 23))
            .putInt(KEY_WATER_END_MINUTE, config.endMinute.coerceIn(0, 59))
            .putLong(KEY_WATER_LAST_REMINDER_AT, config.lastReminderAtMillis)
            .putLong(KEY_WATER_LAST_DRINK_AT, config.lastDrinkAtMillis)
            .putLong(KEY_WATER_SNOOZED_UNTIL, config.snoozedUntilMillis)
            .putLong(KEY_WATER_PAUSED_UNTIL, config.pausedUntilMillis)
            .apply()
    }

    fun recordWaterReminderSent(context: Context) {
        val current = getWaterModeConfig(context)
        setWaterModeConfig(
            context,
            current.copy(
                lastReminderAtMillis = System.currentTimeMillis(),
                snoozedUntilMillis = 0L
            )
        )
    }

    fun recordWaterDrankNow(context: Context) {
        val now = System.currentTimeMillis()
        val current = getWaterModeConfig(context)
        setWaterModeConfig(
            context,
            current.copy(
                lastDrinkAtMillis = now,
                snoozedUntilMillis = 0L,
                pausedUntilMillis = 0L
            )
        )
    }

    fun snoozeWaterMode(context: Context, minutes: Int) {
        val current = getWaterModeConfig(context)
        setWaterModeConfig(
            context,
            current.copy(
                snoozedUntilMillis = System.currentTimeMillis() + (minutes.coerceAtLeast(1) * 60_000L)
            )
        )
    }

    fun pauseWaterMode(context: Context, hours: Int) {
        val current = getWaterModeConfig(context)
        setWaterModeConfig(
            context,
            current.copy(
                pausedUntilMillis = System.currentTimeMillis() + (hours.coerceAtLeast(1) * 3_600_000L),
                snoozedUntilMillis = 0L
            )
        )
    }

    fun getServerConfig(context: Context): ServerConfig {
        val prefs = prefs(context)
        val envRaw = prefs.getString(KEY_SERVER_ENV, ServerEnvironment.EMULATOR.name)
        val env = ServerEnvironment.entries.firstOrNull { it.name == envRaw } ?: ServerEnvironment.EMULATOR

        val emulatorUrl = prefs.getString(KEY_SERVER_EMULATOR_URL, "http://10.0.2.2:5041/")
            ?: "http://10.0.2.2:5041/"
        val customUrl = prefs.getString(KEY_SERVER_CUSTOM_URL, "") ?: ""

        return ServerConfig(
            environment = env,
            emulatorUrl = emulatorUrl,
            customUrl = customUrl
        )
    }

    fun setServerConfig(context: Context, config: ServerConfig) {
        prefs(context).edit()
            .putString(KEY_SERVER_ENV, config.environment.name)
            .putString(KEY_SERVER_EMULATOR_URL, config.emulatorUrl)
            .putString(KEY_SERVER_CUSTOM_URL, config.customUrl)
            .apply()
    }
}
