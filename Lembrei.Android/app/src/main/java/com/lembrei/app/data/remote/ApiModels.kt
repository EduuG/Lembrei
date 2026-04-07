package com.lembrei.app.data.remote

data class NetworkTaskDto(
    val id: String,
    val title: String,
    val dueDate: String,
    val updatedAt: String,
    val deleted: Boolean,
    val reminderType: String,
    val weekdaysCsv: String?,
    val timeHour: Int?,
    val timeMinute: Int?,
    val completed: Boolean,
    val completedForEpochDay: Long?,
    val alarmMode: Boolean
)

data class SyncRequestDto(
    val tasks: List<NetworkTaskDto>
)
