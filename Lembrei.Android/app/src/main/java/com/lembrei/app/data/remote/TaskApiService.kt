package com.lembrei.app.data.remote

import retrofit2.http.Body
import retrofit2.http.GET
import retrofit2.http.POST

interface TaskApiService {
    @GET("tasks")
    suspend fun getTasks(): List<NetworkTaskDto>

    @POST("tasks")
    suspend fun upsertTask(@Body task: NetworkTaskDto): NetworkTaskDto

    @POST("sync")
    suspend fun sync(@Body request: SyncRequestDto): List<NetworkTaskDto>
}
