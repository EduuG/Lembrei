package com.lembrei.app.data.local

import androidx.room.Dao
import androidx.room.Insert
import androidx.room.OnConflictStrategy
import androidx.room.Query
import kotlinx.coroutines.flow.Flow

@Dao
interface TaskDao {
    @Query("SELECT * FROM tasks ORDER BY dueDateEpochMillis ASC")
    fun observeAll(): Flow<List<TaskEntity>>

    @Query("SELECT * FROM tasks WHERE deleted = 0 ORDER BY dueDateEpochMillis ASC")
    fun observeActive(): Flow<List<TaskEntity>>

    @Query("SELECT * FROM tasks WHERE dirty = 1")
    suspend fun getDirtyTasks(): List<TaskEntity>

    @Query("SELECT * FROM tasks")
    suspend fun getAllTasks(): List<TaskEntity>

    @Query("SELECT * FROM tasks WHERE id = :id LIMIT 1")
    suspend fun findById(id: String): TaskEntity?

    @Query("SELECT COUNT(*) FROM tasks WHERE deleted = 0 AND completed = 0 AND dueDateEpochMillis < :nowEpochMillis")
    suspend fun countOverduePending(nowEpochMillis: Long): Int

    @Query("DELETE FROM tasks WHERE id = :id")
    suspend fun deleteById(id: String)

    @Insert(onConflict = OnConflictStrategy.REPLACE)
    suspend fun upsert(task: TaskEntity)

    @Insert(onConflict = OnConflictStrategy.REPLACE)
    suspend fun upsertAll(tasks: List<TaskEntity>)

    @Query("DELETE FROM tasks")
    suspend fun deleteAll()

    @Query("UPDATE tasks SET dirty = 1, updatedAtEpochMillis = CASE WHEN updatedAtEpochMillis >= :updatedAtEpochMillis THEN updatedAtEpochMillis + 1 ELSE :updatedAtEpochMillis END")
    suspend fun markAllDirty(updatedAtEpochMillis: Long)
}
