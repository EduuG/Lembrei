package com.lembrei.app

import android.app.Application
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ProcessLifecycleOwner
import androidx.room.Room
import com.lembrei.app.data.TaskRepository
import com.lembrei.app.data.local.AppDatabase
import com.lembrei.app.data.remote.TaskApiService
import com.lembrei.app.notifications.BackgroundStatusNotifier
import com.lembrei.app.notifications.NotificationScheduler
import com.lembrei.app.notifications.OverdueReminderBadge
import com.lembrei.app.notifications.UserSettings
import com.lembrei.app.notifications.WaterReminderScheduler
import com.lembrei.app.sync.SyncScheduler
import com.squareup.moshi.Moshi
import com.squareup.moshi.kotlin.reflect.KotlinJsonAdapterFactory
import retrofit2.Retrofit
import retrofit2.converter.moshi.MoshiConverterFactory

class LembreiApp : Application() {
    lateinit var database: AppDatabase
        private set

    lateinit var taskRepository: TaskRepository
        private set

    override fun onCreate() {
        super.onCreate()

        val db = Room.databaseBuilder(
            applicationContext,
            AppDatabase::class.java,
            "lembrei.db"
        )
            .addMigrations(AppDatabase.MIGRATION_2_3)
            .fallbackToDestructiveMigration()
            .build()

        database = db

        val moshi = Moshi.Builder()
            .add(KotlinJsonAdapterFactory())
            .build()

        val apiFactory: (String) -> TaskApiService = { baseUrl ->
            Retrofit.Builder()
                .baseUrl(baseUrl)
                .addConverterFactory(MoshiConverterFactory.create(moshi))
                .build()
                .create(TaskApiService::class.java)
        }

        val serverConfig = UserSettings.getServerConfig(applicationContext)
        val notificationScheduler = NotificationScheduler(applicationContext)

        taskRepository = TaskRepository(
            appContext = applicationContext,
            db = db,
            apiFactory = apiFactory,
            initialBaseUrl = serverConfig.resolvedBaseUrl(),
            notificationScheduler = notificationScheduler
        )

        OverdueReminderBadge.refreshAsync(applicationContext)

        SyncScheduler.schedulePeriodicSync(this)
        WaterReminderScheduler(this).reschedule()

        ProcessLifecycleOwner.get().lifecycle.addObserver(object : DefaultLifecycleObserver {
            override fun onStart(owner: LifecycleOwner) {
                BackgroundStatusNotifier.hide(this@LembreiApp)
            }

            override fun onStop(owner: LifecycleOwner) {
                BackgroundStatusNotifier.show(this@LembreiApp)
            }
        })
    }
}
