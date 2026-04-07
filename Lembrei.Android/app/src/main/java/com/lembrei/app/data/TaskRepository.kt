package com.lembrei.app.data

import android.content.Context
import android.util.Log
import androidx.room.withTransaction
import com.lembrei.app.data.local.AppDatabase
import com.lembrei.app.data.local.TaskEntity
import com.lembrei.app.data.remote.NetworkTaskDto
import com.lembrei.app.data.remote.SyncRequestDto
import com.lembrei.app.data.remote.TaskApiService
import com.lembrei.app.notifications.NotificationScheduler
import com.lembrei.app.notifications.OverdueReminderBadge
import kotlinx.coroutines.flow.Flow
import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.OffsetDateTime
import java.time.ZoneId
import java.time.ZoneOffset
import java.time.format.DateTimeFormatter
import java.util.UUID

const val REMINDER_TYPE_TEMPORARY = "TEMPORARY"
const val REMINDER_TYPE_FREQUENT = "FREQUENT"

class TaskRepository(
    private val appContext: Context,
    private val db: AppDatabase,
    private val apiFactory: (String) -> TaskApiService,
    initialBaseUrl: String,
    private val notificationScheduler: NotificationScheduler
) {
    private companion object {
        const val TAG = "TaskRepository"
    }

    @Volatile
    private var api: TaskApiService = apiFactory(normalizeBaseUrl(initialBaseUrl))

    @Volatile
    private var apiBaseUrl: String = normalizeBaseUrl(initialBaseUrl)

    fun currentApiBaseUrl(): String = apiBaseUrl

    suspend fun updateApiBaseUrl(baseUrl: String): Boolean {
        val normalized = normalizeBaseUrl(baseUrl)
        if (normalized == apiBaseUrl) {
            return true
        }

        return runCatching {
            api = apiFactory(normalized)
            apiBaseUrl = normalized
            db.taskDao().markAllDirty(System.currentTimeMillis())
            true
        }.onFailure { ex ->
            Log.e(TAG, "Failed to update API base URL to $normalized", ex)
        }.getOrDefault(false)
    }

    private fun normalizeBaseUrl(raw: String): String {
        var value = raw.trim()
        if (value.isEmpty()) {
            value = "http://10.0.2.2:5041/"
        }
        if (!value.startsWith("http://") && !value.startsWith("https://")) {
            value = "http://$value"
        }
        if (!value.endsWith('/')) {
            value += "/"
        }
        return value
    }

    private fun nextMonotonicUpdatedAt(previous: Long): Long {
        val now = System.currentTimeMillis()
        return maxOf(now, previous + 1)
    }

    private fun normalizeTaskId(id: String): String = id.trim().lowercase()

    fun observeActiveTasks(): Flow<List<TaskEntity>> = db.taskDao().observeActive()

    suspend fun isServerAvailable(): Boolean {
        return runCatching {
            api.getTasks()
            true
        }.getOrDefault(false)
    }

    suspend fun refreshFromServer(): Boolean {
        return runCatching {
            val merged = api.getTasks()
            applyMergedTasks(merged)
            true
        }.onFailure { ex ->
            Log.e(TAG, "Refresh from server failed.", ex)
        }.getOrDefault(false)
    }

    suspend fun createTask(
        title: String,
        dueDateEpochMillis: Long,
        notificationSoundUri: String?,
        alarmMode: Boolean,
        reminderType: String,
        weekdaysCsv: String?,
        timeHour: Int?,
        timeMinute: Int?
    ): TaskEntity {
        val now = System.currentTimeMillis()
        val entity = TaskEntity(
            id = UUID.randomUUID().toString(),
            title = title,
            dueDateEpochMillis = dueDateEpochMillis,
            updatedAtEpochMillis = now,
            deleted = false,
            reminderType = reminderType,
            weekdaysCsv = weekdaysCsv,
            timeHour = timeHour,
            timeMinute = timeMinute,
            completed = false,
            completedForEpochDay = null,
            dirty = true,
            notificationSoundUri = notificationSoundUri,
            alarmMode = alarmMode
        )

        db.taskDao().upsert(entity)
        safelyScheduleNotification(entity)
        refreshOverdueBadge()
        return entity
    }

    suspend fun updateTask(
        id: String,
        title: String,
        dueDateEpochMillis: Long,
        notificationSoundUri: String?,
        alarmMode: Boolean,
        reminderType: String,
        weekdaysCsv: String?,
        timeHour: Int?,
        timeMinute: Int?
    ) {
        val existing = db.taskDao().findById(normalizeTaskId(id)) ?: return
        val updated = existing.copy(
            title = title,
            dueDateEpochMillis = dueDateEpochMillis,
            notificationSoundUri = notificationSoundUri,
            alarmMode = alarmMode,
            reminderType = reminderType,
            weekdaysCsv = weekdaysCsv,
            timeHour = timeHour,
            timeMinute = timeMinute,
            updatedAtEpochMillis = nextMonotonicUpdatedAt(existing.updatedAtEpochMillis),
            dirty = true
        )
        db.taskDao().upsert(updated)
        safelyScheduleNotification(updated)
        refreshOverdueBadge()
    }

    suspend fun softDeleteTask(id: String) {
        val existing = db.taskDao().findById(normalizeTaskId(id)) ?: return
        val deleted = existing.copy(
            deleted = true,
            updatedAtEpochMillis = nextMonotonicUpdatedAt(existing.updatedAtEpochMillis),
            dirty = true
        )
        db.taskDao().upsert(deleted)
        safelyCancelNotification(id)
        refreshOverdueBadge()
    }

    suspend fun completeTask(id: String) {
        val existing = db.taskDao().findById(normalizeTaskId(id)) ?: return
        val todayEpochDay = LocalDate.now(ZoneId.systemDefault()).toEpochDay()
        val nextUpdatedAt = nextMonotonicUpdatedAt(existing.updatedAtEpochMillis)

        val updated = if (existing.reminderType == REMINDER_TYPE_FREQUENT) {
            val nextDue = nextFrequentDueEpochMillis(
                weekdaysCsv = existing.weekdaysCsv,
                hour = existing.timeHour,
                minute = existing.timeMinute
            )

            existing.copy(
                completedForEpochDay = todayEpochDay,
                completed = false,
                dueDateEpochMillis = nextDue,
                updatedAtEpochMillis = nextUpdatedAt,
                dirty = true
            )
        } else {
            existing.copy(
                completed = true,
                completedForEpochDay = null,
                updatedAtEpochMillis = nextUpdatedAt,
                dirty = true
            )
        }

        db.taskDao().upsert(updated)

        if (updated.completed || updated.deleted) {
            safelyCancelNotification(updated.id)
        } else {
            safelyScheduleNotification(updated)
        }

        refreshOverdueBadge()
    }

    suspend fun uncompleteTask(id: String) {
        val existing = db.taskDao().findById(normalizeTaskId(id)) ?: return

        val updated = existing.copy(
            completed = false,
            completedForEpochDay = null,
            updatedAtEpochMillis = nextMonotonicUpdatedAt(existing.updatedAtEpochMillis),
            dirty = true
        )

        db.taskDao().upsert(updated)
        safelyScheduleNotification(updated)
        refreshOverdueBadge()
    }

    suspend fun syncNow(): Boolean {
        repairInvalidDirtyTaskIds()

        val primaryResult = runCatching {
            val dirtyTasks = db.taskDao().getDirtyTasks()
            val payload = dirtyTasks.map { it.toNetworkDto() }
            val merged = api.sync(SyncRequestDto(tasks = payload))
            applyMergedTasks(merged)
            true
        }

        if (primaryResult.isSuccess) {
            return true
        }

        Log.w(TAG, "Primary /sync failed. Trying fallback sync via /tasks + /tasks GET.", primaryResult.exceptionOrNull())

        val fallbackResult = runCatching {
            val dirtyTasks = db.taskDao().getDirtyTasks()
            var hadPushError = false
            dirtyTasks.forEach { task ->
                val pushed = runCatching {
                    api.upsertTask(task.toNetworkDto())
                }.onFailure { ex ->
                    hadPushError = true
                    Log.e(TAG, "Fallback push failed for task id=${task.id}", ex)
                }.isSuccess

                if (pushed) {
                    Log.d(TAG, "Fallback push ok for task id=${task.id}")
                }
            }

            val merged = api.getTasks()
            applyMergedTasks(merged)
            !hadPushError
        }

        fallbackResult.exceptionOrNull()?.let {
            Log.e(TAG, "Fallback sync failed.", it)
        }

        return fallbackResult.getOrDefault(false)
    }

    private suspend fun repairInvalidDirtyTaskIds() {
        val dirtyTasks = db.taskDao().getDirtyTasks()
        for (task in dirtyTasks) {
            val valid = runCatching { UUID.fromString(task.id) }.isSuccess
            if (valid) {
                continue
            }

            val repairedId = UUID.randomUUID().toString()
            val repaired = task.copy(
                id = repairedId,
                updatedAtEpochMillis = nextMonotonicUpdatedAt(task.updatedAtEpochMillis),
                dirty = true
            )

            db.withTransaction {
                db.taskDao().upsert(repaired)
                db.taskDao().deleteById(task.id)
            }

            Log.w(TAG, "Repaired invalid task id old=${task.id} new=$repairedId")
        }
    }

    private suspend fun applyMergedTasks(merged: List<NetworkTaskDto>) {
        val currentById = db.taskDao().getAllTasks().associateBy { normalizeTaskId(it.id) }
        val remoteEntitiesById = merged.mapNotNull { remote ->
            runCatching {
                val normalizedId = normalizeTaskId(remote.id)
                val localSound = currentById[normalizedId]?.notificationSoundUri
                remote.toEntity(
                    dirty = false,
                    notificationSoundUri = localSound
                )
            }.onFailure { ex ->
                Log.e(TAG, "Skipping malformed task during merge. id=${remote.id}", ex)
            }.getOrNull()
        }.associateBy { normalizeTaskId(it.id) }.toMutableMap()

        if (merged.isNotEmpty() && remoteEntitiesById.isEmpty()) {
            throw IllegalStateException("Server merge payload could not be parsed.")
        }

        for ((id, local) in currentById) {
            val remote = remoteEntitiesById[id]
            when {
                remote == null -> remoteEntitiesById[id] = local
                local.dirty && isSameSyncState(local, remote) -> {
                    remoteEntitiesById[id] = remote.copy(
                        dirty = false,
                        notificationSoundUri = local.notificationSoundUri,
                        alarmMode = local.alarmMode
                    )
                }
                local.dirty && local.updatedAtEpochMillis > remote.updatedAtEpochMillis -> {
                    remoteEntitiesById[id] = local
                }
            }
        }

        val mergedEntities = remoteEntitiesById.values.toList()

        db.withTransaction {
            db.taskDao().deleteAll()
            db.taskDao().upsertAll(mergedEntities)
        }

        val all = db.taskDao().getAllTasks()
        all.forEach { task ->
            if (task.deleted || (task.reminderType == REMINDER_TYPE_TEMPORARY && task.completed)) {
                safelyCancelNotification(task.id)
            } else {
                safelyScheduleNotification(task)
            }
        }

        refreshOverdueBadge()
    }

    private fun isSameSyncState(local: TaskEntity, remote: TaskEntity): Boolean {
        return local.title == remote.title &&
            local.dueDateEpochMillis == remote.dueDateEpochMillis &&
            local.deleted == remote.deleted &&
            local.reminderType == remote.reminderType &&
            local.weekdaysCsv == remote.weekdaysCsv &&
            local.timeHour == remote.timeHour &&
            local.timeMinute == remote.timeMinute &&
            local.completed == remote.completed &&
            local.completedForEpochDay == remote.completedForEpochDay
    }

    private fun safelyScheduleNotification(task: TaskEntity) {
        runCatching {
            notificationScheduler.scheduleTaskNotification(task)
        }.onFailure { ex ->
            Log.e(TAG, "Failed to schedule notification for task ${task.id}", ex)
        }
    }

    private fun safelyCancelNotification(taskId: String) {
        runCatching {
            notificationScheduler.cancelTaskNotification(taskId)
        }.onFailure { ex ->
            Log.e(TAG, "Failed to cancel notification for task $taskId", ex)
        }
    }

    private suspend fun refreshOverdueBadge() {
        OverdueReminderBadge.refresh(appContext)
    }

    private fun TaskEntity.toNetworkDto(): NetworkTaskDto = NetworkTaskDto(
        id = normalizeTaskId(id),
        title = title,
        dueDate = Instant.ofEpochMilli(dueDateEpochMillis).toString(),
        updatedAt = Instant.ofEpochMilli(updatedAtEpochMillis).toString(),
        deleted = deleted,
        reminderType = reminderType,
        weekdaysCsv = weekdaysCsv,
        timeHour = timeHour,
        timeMinute = timeMinute,
        completed = completed,
        completedForEpochDay = completedForEpochDay,
        alarmMode = alarmMode
    )

    private fun NetworkTaskDto.toEntity(
        dirty: Boolean,
        notificationSoundUri: String?
    ): TaskEntity = TaskEntity(
        id = normalizeTaskId(id),
        title = title,
        dueDateEpochMillis = parseBackendDateTimeToEpochMillis(dueDate),
        updatedAtEpochMillis = parseBackendDateTimeToEpochMillis(updatedAt),
        deleted = deleted,
        reminderType = reminderType,
        weekdaysCsv = weekdaysCsv,
        timeHour = timeHour,
        timeMinute = timeMinute,
        completed = completed,
        completedForEpochDay = completedForEpochDay,
        dirty = dirty,
        notificationSoundUri = notificationSoundUri,
        alarmMode = this.alarmMode
    )

    private fun parseBackendDateTimeToEpochMillis(raw: String): Long {
        // Backend can serialize DateTime as UTC with Z, with offset, or without zone.
        return runCatching { Instant.parse(raw).toEpochMilli() }
            .recoverCatching { OffsetDateTime.parse(raw).toInstant().toEpochMilli() }
            .recoverCatching {
                LocalDateTime.parse(raw, DateTimeFormatter.ISO_LOCAL_DATE_TIME)
                    .toInstant(ZoneOffset.UTC)
                    .toEpochMilli()
            }
            .getOrElse {
                throw IllegalArgumentException("Unsupported datetime format from backend: $raw", it)
            }
    }

    private fun nextFrequentDueEpochMillis(
        weekdaysCsv: String?,
        hour: Int?,
        minute: Int?
    ): Long {
        val zone = ZoneId.systemDefault()
        val today = LocalDate.now(zone)
        val validWeekdays = parseWeekdays(weekdaysCsv)

        if (validWeekdays.isEmpty() || hour == null || minute == null) {
            return System.currentTimeMillis() + 86_400_000L
        }

        for (offset in 1..14) {
            val candidateDate = today.plusDays(offset.toLong())
            val dayValue = candidateDate.dayOfWeek.value
            if (dayValue !in validWeekdays) {
                continue
            }

            val candidate = candidateDate.atTime(hour, minute)
            return candidate.atZone(zone).toInstant().toEpochMilli()
        }

        return today.plusDays(1).atTime(hour, minute)
            .atZone(zone)
            .toInstant()
            .toEpochMilli()
    }

    private fun parseWeekdays(weekdaysCsv: String?): Set<Int> {
        return weekdaysCsv
            ?.split(',')
            ?.mapNotNull { it.trim().toIntOrNull() }
            ?.filter { it in 1..7 }
            ?.toSet()
            .orEmpty()
    }
}
