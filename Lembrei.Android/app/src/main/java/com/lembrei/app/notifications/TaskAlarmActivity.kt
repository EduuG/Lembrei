package com.lembrei.app.notifications

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.lembrei.app.notifications.UserSettings
import com.lembrei.app.ui.LembreiTheme

class TaskAlarmActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val taskId = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_ID).orEmpty()
        val title = intent.getStringExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE).orEmpty().ifBlank { "Lembrete" }
        val soundUri = intent.getStringExtra(TaskAlarmReceiver.EXTRA_SOUND_URI)
        val themeMode = UserSettings.getThemeMode(this)

        setContent {
            LembreiTheme(themeMode = themeMode) {
                AlarmScreen(
                    title = title,
                    onDismiss = {
                        sendBroadcast(
                            TaskAlarmActionReceiverIntentFactory.dismiss(
                                context = this,
                                taskId = taskId,
                                title = title,
                                soundUri = soundUri
                            )
                        )
                        finish()
                    },
                    onSnooze = {
                        sendBroadcast(
                            TaskAlarmActionReceiverIntentFactory.snooze10(
                                context = this,
                                taskId = taskId,
                                title = title,
                                soundUri = soundUri
                            )
                        )
                        finish()
                    }
                )
            }
        }
    }
}

@Composable
private fun AlarmScreen(
    title: String,
    onDismiss: () -> Unit,
    onSnooze: () -> Unit
) {
    val currentTime = remember {
        java.time.LocalTime.now().format(java.time.format.DateTimeFormatter.ofPattern("HH:mm:ss"))
    }

    Surface(
        modifier = Modifier.fillMaxSize(),
        color = MaterialTheme.colorScheme.background
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(32.dp),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Text(
                "ALARME",
                style = MaterialTheme.typography.displaySmall,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.padding(bottom = 24.dp)
            )

            Text(
                text = title,
                style = MaterialTheme.typography.titleLarge,
                modifier = Modifier.padding(bottom = 32.dp),
                textAlign = TextAlign.Center
            )

            androidx.compose.material3.Card(
                modifier = Modifier
                    .fillMaxWidth(0.8f)
                    .padding(bottom = 32.dp),
                colors = androidx.compose.material3.CardDefaults.cardColors(
                    containerColor = MaterialTheme.colorScheme.surfaceVariant
                )
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(20.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Text("Hora atual", style = MaterialTheme.typography.bodySmall)
                    Text(
                        text = currentTime,
                        style = MaterialTheme.typography.headlineSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(0.9f),
                horizontalArrangement = Arrangement.spacedBy(16.dp)
            ) {
                Button(
                    onClick = onDismiss,
                    modifier = Modifier
                        .weight(1f)
                        .height(56.dp),
                    shape = androidx.compose.foundation.shape.RoundedCornerShape(12.dp)
                ) {
                    Text("Parar", style = MaterialTheme.typography.labelLarge)
                }
                Button(
                    onClick = onSnooze,
                    modifier = Modifier
                        .weight(1f)
                        .height(56.dp),
                    shape = androidx.compose.foundation.shape.RoundedCornerShape(12.dp)
                ) {
                    Text("Adiar 10 min", style = MaterialTheme.typography.labelLarge)
                }
            }
        }
    }
}

private object TaskAlarmActionReceiverIntentFactory {
    fun dismiss(context: TaskAlarmActivity, taskId: String, title: String, soundUri: String?) =
        android.content.Intent(context, TaskAlarmActionReceiver::class.java).apply {
            action = TaskAlarmActionReceiver.ACTION_DISMISS
            putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
            putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, title)
            putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, soundUri)
        }

    fun snooze10(context: TaskAlarmActivity, taskId: String, title: String, soundUri: String?) =
        android.content.Intent(context, TaskAlarmActionReceiver::class.java).apply {
            action = TaskAlarmActionReceiver.ACTION_SNOOZE_10
            putExtra(TaskAlarmReceiver.EXTRA_TASK_ID, taskId)
            putExtra(TaskAlarmReceiver.EXTRA_TASK_TITLE, title)
            putExtra(TaskAlarmReceiver.EXTRA_SOUND_URI, soundUri)
        }
}
