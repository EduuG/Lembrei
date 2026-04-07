package com.lembrei.app.ui

import android.util.Log
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.viewModelScope
import com.lembrei.app.data.REMINDER_TYPE_FREQUENT
import com.lembrei.app.data.REMINDER_TYPE_TEMPORARY
import com.lembrei.app.data.TaskRepository
import com.lembrei.app.data.local.TaskEntity
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.LocalTime
import java.time.ZoneId

enum class ReminderFrequency {
    TEMPORARY,
    FREQUENT
}

enum class ServerStatus {
    Checking,
    Connected,
    Unreachable
}

class MainViewModel(
    private val repository: TaskRepository
) : ViewModel() {
    private companion object {
        const val TAG = "MainViewModel"
        const val PASSIVE_SYNC_INTERVAL_MS = 60_000L
    }

    val tasks: StateFlow<List<TaskEntity>> = repository.observeActiveTasks()
        .map { list -> list.filterNot { it.deleted } }
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyList())

    private val _messages = MutableSharedFlow<String>()
    val messages = _messages.asSharedFlow()

    private val _serverStatus = MutableStateFlow(ServerStatus.Checking)
    val serverStatus: StateFlow<ServerStatus> = _serverStatus

    private val _isSyncing = MutableStateFlow(false)
    val isSyncing: StateFlow<Boolean> = _isSyncing

    private var healthCheckFailures = 0
    private var lastPassiveSyncAtMillis = 0L

    init {
        bootstrapInitialData()
        startServerHealthMonitor()
    }

    fun createTask(title: String, dueHour: Int, dueMinute: Int, soundUri: String?, alarmMode: Boolean) {
        createTemporaryTask(
            title = title,
            dueEpochMillis = nextDueEpochMillis(dueHour, dueMinute),
            soundUri = soundUri,
            alarmMode = alarmMode
        )
    }

    fun createTemporaryTask(title: String, dueEpochMillis: Long, soundUri: String?, alarmMode: Boolean) {

        viewModelScope.launch {
            repository.createTask(
                title = title,
                dueDateEpochMillis = dueEpochMillis,
                notificationSoundUri = soundUri,
                alarmMode = alarmMode,
                reminderType = REMINDER_TYPE_TEMPORARY,
                weekdaysCsv = null,
                timeHour = null,
                timeMinute = null
            )

            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete criado e sincronizado"
            } else {
                "Lembrete salvo localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun createFrequentTask(
        title: String,
        weekdays: Set<Int>,
        hour: Int,
        minute: Int,
        soundUri: String?,
        alarmMode: Boolean
    ) {
        val dueDate = nextFrequentDueEpochMillis(weekdays, hour, minute)

        viewModelScope.launch {
            repository.createTask(
                title = title,
                dueDateEpochMillis = dueDate,
                notificationSoundUri = soundUri,
                alarmMode = alarmMode,
                reminderType = REMINDER_TYPE_FREQUENT,
                weekdaysCsv = weekdays.sorted().joinToString(","),
                timeHour = hour,
                timeMinute = minute
            )

            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete criado e sincronizado"
            } else {
                "Lembrete salvo localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun updateTask(
        task: TaskEntity,
        title: String,
        frequency: ReminderFrequency,
        dateEpochMillis: Long,
        dueHour: Int,
        dueMinute: Int,
        soundUri: String?,
        alarmMode: Boolean,
        weekdays: Set<Int>? = null
    ) {
        val reminderType = if (frequency == ReminderFrequency.FREQUENT) {
            REMINDER_TYPE_FREQUENT
        } else {
            REMINDER_TYPE_TEMPORARY
        }

        val dueDate = runCatching {
            if (reminderType == REMINDER_TYPE_FREQUENT) {
                val resolvedWeekdays = weekdays ?: parseWeekdays(task.weekdaysCsv)
                nextFrequentDueEpochMillis(resolvedWeekdays, dueHour, dueMinute)
            } else {
                combineDateAndTime(dateEpochMillis, dueHour, dueMinute)
            }
        }.getOrDefault(task.dueDateEpochMillis)

        val weekdaysCsv = if (reminderType == REMINDER_TYPE_FREQUENT) {
            (weekdays ?: parseWeekdays(task.weekdaysCsv)).sorted().joinToString(",")
        } else {
            null
        }

        val hourValue = if (reminderType == REMINDER_TYPE_FREQUENT) dueHour else null
        val minuteValue = if (reminderType == REMINDER_TYPE_FREQUENT) dueMinute else null

        viewModelScope.launch {
            repository.updateTask(
                id = task.id,
                title = title,
                dueDateEpochMillis = dueDate,
                notificationSoundUri = soundUri,
                alarmMode = alarmMode,
                reminderType = reminderType,
                weekdaysCsv = weekdaysCsv,
                timeHour = hourValue,
                timeMinute = minuteValue
            )
            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete atualizado e sincronizado"
            } else {
                "Lembrete atualizado localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun deleteTask(taskId: String) {
        viewModelScope.launch {
            repository.softDeleteTask(taskId)
            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete removido e sincronizado"
            } else {
                "Lembrete removido localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun completeTask(taskId: String) {
        viewModelScope.launch {
            repository.completeTask(taskId)
            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete concluido e sincronizado"
            } else {
                "Lembrete concluido localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun uncompleteTask(taskId: String) {
        viewModelScope.launch {
            repository.uncompleteTask(taskId)
            val synced = trySyncNow()
            val message = if (synced) {
                "Lembrete reaberto e sincronizado"
            } else {
                "Lembrete reaberto localmente. Servidor indisponivel, sera sincronizado depois."
            }
            _messages.emit(message)
        }
    }

    fun syncNow(showMessage: Boolean = true) {
        viewModelScope.launch {
            _isSyncing.value = true
            val synced = trySyncNow(silent = false)
            _isSyncing.value = false
            if (showMessage) {
                val message = if (synced) {
                    "Sincronizacao concluida"
                } else {
                    "Falha na sincronizacao. Verifique o servidor."
                }
                _messages.emit(message)
            }
        }
    }

    fun syncSilently() {
        viewModelScope.launch {
            tryRefreshFromServerSilently()
        }
    }

    fun applyServerBaseUrl(baseUrl: String) {
        viewModelScope.launch {
            _isSyncing.value = true
            val updated = repository.updateApiBaseUrl(baseUrl)
            val synced = if (updated) {
                trySyncNow(silent = false)
            } else {
                false
            }
            _isSyncing.value = false

            val message = when {
                !updated -> "Falha ao aplicar novo servidor."
                synced -> "Servidor atualizado e sincronizacao concluida."
                else -> "Servidor atualizado. Dados locais preservados para sincronizar depois."
            }
            _messages.emit(message)
        }
    }

    fun extractDueTime(task: TaskEntity): Pair<Int, Int> {
        if (task.reminderType == REMINDER_TYPE_FREQUENT && task.timeHour != null && task.timeMinute != null) {
            return task.timeHour to task.timeMinute
        }

        val localDateTime = LocalDateTime.ofInstant(
            Instant.ofEpochMilli(task.dueDateEpochMillis),
            ZoneId.systemDefault()
        )
        return localDateTime.hour to localDateTime.minute
    }

    fun extractWeekdays(task: TaskEntity): Set<Int> = parseWeekdays(task.weekdaysCsv)

    fun isCompleted(task: TaskEntity): Boolean {
        return if (task.reminderType == REMINDER_TYPE_FREQUENT) {
            val todayEpochDay = LocalDate.now(ZoneId.systemDefault()).toEpochDay()
            task.completedForEpochDay == todayEpochDay
        } else {
            task.completed
        }
    }

    fun isPending(task: TaskEntity): Boolean = !isCompleted(task)

    private fun nextDueEpochMillis(hour: Int, minute: Int): Long {
        val zone = ZoneId.systemDefault()
        val now = LocalDateTime.now(zone)
        val targetTime = LocalTime.of(hour, minute)

        var target = now.withHour(targetTime.hour)
            .withMinute(targetTime.minute)
            .withSecond(0)
            .withNano(0)

        if (!target.isAfter(now)) {
            target = target.plusDays(1)
        }

        return target.atZone(zone).toInstant().toEpochMilli()
    }

    private fun combineDateAndTime(dateEpochMillis: Long, hour: Int, minute: Int): Long {
        val localDate = Instant.ofEpochMilli(dateEpochMillis)
            .atZone(ZoneId.systemDefault())
            .toLocalDate()

        return localDate.atTime(hour, minute)
            .atZone(ZoneId.systemDefault())
            .toInstant()
            .toEpochMilli()
    }

    private fun nextFrequentDueEpochMillis(
        weekdays: Set<Int>,
        hour: Int,
        minute: Int
    ): Long {
        val zone = ZoneId.systemDefault()
        val now = LocalDateTime.now(zone)

        if (weekdays.isEmpty()) {
            return nextDueEpochMillis(hour, minute)
        }

        for (offset in 0..7) {
            val candidateDate = now.toLocalDate().plusDays(offset.toLong())
            if (candidateDate.dayOfWeek.value !in weekdays) {
                continue
            }

            val candidate = candidateDate.atTime(hour, minute)
            if (candidate.isAfter(now)) {
                return candidate.atZone(zone).toInstant().toEpochMilli()
            }
        }

        return now.plusDays(1).withHour(hour).withMinute(minute).withSecond(0).withNano(0)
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

    private suspend fun trySyncNow(silent: Boolean = false): Boolean {
        val synced = runCatching {
            repository.syncNow()
        }.getOrElse { ex ->
            Log.e(TAG, "Sync now failed", ex)
            false
        }

        if (silent) {
            return synced
        }

        _serverStatus.value = if (synced) {
            healthCheckFailures = 0
            ServerStatus.Connected
        } else {
            ServerStatus.Unreachable
        }

        return synced
    }

    private suspend fun tryRefreshFromServerSilently(): Boolean {
        val synced = repository.refreshFromServer()
        _serverStatus.value = if (synced) {
            healthCheckFailures = 0
            ServerStatus.Connected
        } else {
            ServerStatus.Unreachable
        }
        return synced
    }

    private fun bootstrapInitialData() {
        viewModelScope.launch {
            tryRefreshFromServerSilently()
        }
    }

    private fun startServerHealthMonitor() {
        viewModelScope.launch {
            while (isActive) {
                val isAvailable = runCatching { repository.isServerAvailable() }
                    .getOrDefault(false)

                if (isAvailable) {
                    healthCheckFailures = 0
                    _serverStatus.value = ServerStatus.Connected

                    val now = System.currentTimeMillis()
                    val shouldPassiveSync = !_isSyncing.value &&
                        (now - lastPassiveSyncAtMillis >= PASSIVE_SYNC_INTERVAL_MS)

                    if (shouldPassiveSync) {
                        val synced = tryRefreshFromServerSilently()
                        if (synced) {
                            lastPassiveSyncAtMillis = System.currentTimeMillis()
                        }
                    }
                } else {
                    healthCheckFailures += 1

                    // Avoid brief false negatives when the device is in transition.
                    if (healthCheckFailures >= 2) {
                        _serverStatus.value = ServerStatus.Unreachable
                    }
                }

                delay(15_000)
            }
        }
    }

    class Factory(private val repository: TaskRepository) : ViewModelProvider.Factory {
        @Suppress("UNCHECKED_CAST")
        override fun <T : ViewModel> create(modelClass: Class<T>): T {
            return MainViewModel(repository) as T
        }
    }
}
