package com.lembrei.app.data.local

import androidx.room.Entity
import androidx.room.PrimaryKey

@Entity(tableName = "tasks")
data class TaskEntity(
    @PrimaryKey val id: String,
    val title: String,
    val dueDateEpochMillis: Long,
    val updatedAtEpochMillis: Long,
    val deleted: Boolean,
    val reminderType: String,
    val weekdaysCsv: String?,
    val timeHour: Int?,
    val timeMinute: Int?,
    val completed: Boolean,
    val completedForEpochDay: Long?,
    val dirty: Boolean,
    val notificationSoundUri: String?,
    val alarmMode: Boolean
)
