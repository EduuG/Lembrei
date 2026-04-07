package com.lembrei.app.ui

import android.Manifest
import android.app.AlarmManager
import android.app.DatePickerDialog
import android.app.TimePickerDialog
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material.ExperimentalMaterialApi
import androidx.compose.material.pullrefresh.PullRefreshIndicator
import androidx.compose.material.pullrefresh.pullRefresh
import androidx.compose.material.pullrefresh.rememberPullRefreshState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Brightness4
import androidx.compose.material.icons.filled.Brightness7
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.CloudDone
import androidx.compose.material.icons.filled.CloudOff
import androidx.compose.material.icons.filled.CloudUpload
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.SettingsSuggest
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.DrawerValue
import androidx.compose.material3.ElevatedButton
import androidx.compose.material3.ElevatedCard
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalDrawerSheet
import androidx.compose.material3.ModalNavigationDrawer
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberDrawerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.lembrei.app.BuildConfig
import com.lembrei.app.LembreiApp
import com.lembrei.app.data.REMINDER_TYPE_FREQUENT
import com.lembrei.app.data.local.TaskEntity
import com.lembrei.app.notifications.AppThemeMode
import com.lembrei.app.notifications.NotificationCenter
import com.lembrei.app.notifications.ServerConfig
import com.lembrei.app.notifications.ServerEnvironment
import com.lembrei.app.notifications.UserSettings
import com.lembrei.app.notifications.WaterModeConfig
import com.lembrei.app.notifications.WaterReminderScheduler
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import java.time.Instant
import java.time.LocalDate
import java.time.LocalTime
import java.time.ZoneId
import java.time.temporal.ChronoUnit
import java.time.format.TextStyle
import java.time.format.DateTimeFormatter
import java.net.URI
import java.util.Locale

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()

        val app = application as LembreiApp

        setContent {
            val context = LocalContext.current
            var themeMode by remember { mutableStateOf(UserSettings.getThemeMode(context)) }

            LembreiTheme(themeMode = themeMode) {
                val vm: MainViewModel = viewModel(factory = MainViewModel.Factory(app.taskRepository))
                MainScreen(
                    vm = vm,
                    themeMode = themeMode,
                    onThemeModeChanged = {
                        themeMode = it
                        UserSettings.setThemeMode(context, it)
                    }
                )
            }
        }
    }
}

@Composable
@OptIn(ExperimentalMaterialApi::class)
private fun MainScreen(
    vm: MainViewModel,
    themeMode: AppThemeMode,
    onThemeModeChanged: (AppThemeMode) -> Unit
) {
    val context = LocalContext.current
    val tasks by vm.tasks.collectAsStateWithLifecycle()
    val serverStatus by vm.serverStatus.collectAsStateWithLifecycle()
    val isSyncing by vm.isSyncing.collectAsStateWithLifecycle()
    val snackbarHostState = remember { SnackbarHostState() }
    val drawerState = rememberDrawerState(initialValue = DrawerValue.Closed)
    val scope = rememberCoroutineScope()
    val lifecycleOwner = LocalLifecycleOwner.current

    var showCreateDialog by rememberSaveable { mutableStateOf(false) }
    var showPending by rememberSaveable { mutableStateOf(true) }
    var showCompleted by rememberSaveable { mutableStateOf(false) }
    var editingTaskId by rememberSaveable { mutableStateOf<String?>(null) }
    var actionTaskId by rememberSaveable { mutableStateOf<String?>(null) }
    var vibrationLevel by rememberSaveable { mutableStateOf(UserSettings.getVibrationLevel(context)) }
    var waterModeConfig by remember { mutableStateOf(UserSettings.getWaterModeConfig(context)) }
    var exactAlarmAllowed by remember { mutableStateOf(isExactAlarmAllowed(context)) }
    var serverConfig by remember { mutableStateOf(UserSettings.getServerConfig(context)) }
    var customServerUrl by remember { mutableStateOf(serverConfig.customUrl) }

    var title by remember { mutableStateOf("") }
    var isCreateTitleError by rememberSaveable { mutableStateOf(false) }
    var frequency by rememberSaveable { mutableStateOf(ReminderFrequency.TEMPORARY) }
    var temporaryDateEpochMillis by rememberSaveable { mutableStateOf(System.currentTimeMillis()) }
    var selectedWeekdays by remember { mutableStateOf(setOf(LocalDate.now().dayOfWeek.value)) }
    var dueHour by remember { mutableStateOf(LocalTime.now().hour) }
    var dueMinute by remember { mutableStateOf((LocalTime.now().minute + 5) % 60) }
    var soundUri by remember { mutableStateOf("") }
    var alarmMode by remember { mutableStateOf(false) }
    val waterScheduler = remember(context) { WaterReminderScheduler(context) }

    val persistWaterModeConfig: (WaterModeConfig) -> Unit = { updated ->
        waterModeConfig = updated
        UserSettings.setWaterModeConfig(context, updated)
        waterScheduler.reschedule()
    }

    val pendingTasks = tasks.filter(vm::isPending)
    val completedTasks = tasks.filter(vm::isCompleted)

    var notificationPermissionGranted by remember {
        mutableStateOf(hasNotificationPermission(context))
    }

    val notificationPermissionLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.RequestPermission()
    ) { granted ->
        notificationPermissionGranted = granted
    }

    LaunchedEffect(Unit) {
        vm.messages.collectLatest { message ->
            snackbarHostState.showSnackbar(message)
        }
    }

    LaunchedEffect(notificationPermissionGranted) {
        if (!notificationPermissionGranted && Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            notificationPermissionLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
        }
    }

    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) {
                vm.syncSilently()
                exactAlarmAllowed = isExactAlarmAllowed(context)
            }
        }

        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose {
            lifecycleOwner.lifecycle.removeObserver(observer)
        }
    }

    val pullRefreshState = rememberPullRefreshState(
        refreshing = isSyncing,
        onRefresh = {
            vm.syncNow(showMessage = false)
        }
    )

    androidx.compose.runtime.CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Rtl) {
        ModalNavigationDrawer(
            drawerState = drawerState,
            drawerContent = {
                androidx.compose.runtime.CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
                    ModalDrawerSheet {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .verticalScroll(rememberScrollState())
                                .padding(16.dp),
                            verticalArrangement = Arrangement.spacedBy(12.dp)
                        ) {
                            Text("Configurações", style = MaterialTheme.typography.titleLarge)
                            Text(
                                "Versão ${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                            HorizontalDivider()

                            SettingsSectionHeader("Aparência", Icons.Filled.SettingsSuggest)
                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                item {
                                    FilterChip(
                                        selected = themeMode == AppThemeMode.SYSTEM,
                                        onClick = { onThemeModeChanged(AppThemeMode.SYSTEM) },
                                        label = { Text("Sistema") },
                                        leadingIcon = {
                                            Icon(Icons.Filled.SettingsSuggest, contentDescription = null)
                                        }
                                    )
                                }
                                item {
                                    FilterChip(
                                        selected = themeMode == AppThemeMode.LIGHT,
                                        onClick = { onThemeModeChanged(AppThemeMode.LIGHT) },
                                        label = { Text("Claro") },
                                        leadingIcon = {
                                            Icon(Icons.Filled.Brightness7, contentDescription = null)
                                        }
                                    )
                                }
                                item {
                                    FilterChip(
                                        selected = themeMode == AppThemeMode.DARK,
                                        onClick = { onThemeModeChanged(AppThemeMode.DARK) },
                                        label = { Text("Escuro") },
                                        leadingIcon = {
                                            Icon(Icons.Filled.Brightness4, contentDescription = null)
                                        }
                                    )
                                }
                            }

                            HorizontalDivider()
                            SettingsSectionHeader("Notificações", Icons.Filled.Check)
                            Text("Intensidade da vibração", style = MaterialTheme.typography.titleMedium)
                            Slider(
                                value = vibrationLevel.toFloat(),
                                onValueChange = {
                                    vibrationLevel = it.toInt().coerceIn(0, 3)
                                },
                                onValueChangeFinished = {
                                    UserSettings.setVibrationLevel(context, vibrationLevel)
                                    previewVibration(context, vibrationLevel)
                                },
                                valueRange = 0f..3f,
                                steps = 2
                            )
                            Text(vibrationLabel(vibrationLevel), style = MaterialTheme.typography.bodySmall)

                            ElevatedButton(
                                onClick = {
                                    NotificationCenter.sendImmediateNotification(
                                        context = context,
                                        notificationId = (System.currentTimeMillis() % Int.MAX_VALUE).toInt(),
                                        title = "Teste de notificação",
                                        message = "Se você recebeu isto, está funcionando.",
                                        customSoundUri = null,
                                        vibrationLevel = vibrationLevel
                                    )
                                },
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text("Testar envio de notificação")
                            }

                            Surface(
                                modifier = Modifier.fillMaxWidth(),
                                shape = MaterialTheme.shapes.medium,
                                color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
                            ) {
                                Column(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(horizontal = 12.dp, vertical = 10.dp),
                                    verticalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    Text("Alarmes exatos", style = MaterialTheme.typography.titleMedium)
                                    Text(
                                        if (exactAlarmAllowed) {
                                            "Permissão ativa. O Modo alarme toca no horário com alta precisão."
                                        } else {
                                            "Permissão desativada. O Modo alarme pode cair para notificação comum."
                                        },
                                        style = MaterialTheme.typography.bodySmall,
                                        color = if (exactAlarmAllowed) {
                                            MaterialTheme.colorScheme.onSurfaceVariant
                                        } else {
                                            MaterialTheme.colorScheme.error
                                        }
                                    )

                                    OutlinedButton(
                                        onClick = { openExactAlarmSettings(context) },
                                        modifier = Modifier.fillMaxWidth()
                                    ) {
                                        Text("Abrir permissões de alarme")
                                    }
                                }
                            }

                            HorizontalDivider()
                            SettingsSectionHeader("Servidor", Icons.Filled.Settings)
                            Text("Servidor de sincronização", style = MaterialTheme.typography.titleMedium)
                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                item {
                                    FilterChip(
                                        selected = serverConfig.environment == ServerEnvironment.EMULATOR,
                                        onClick = {
                                            serverConfig = serverConfig.copy(environment = ServerEnvironment.EMULATOR)
                                        },
                                        label = { Text("Emulador") }
                                    )
                                }
                                item {
                                    FilterChip(
                                        selected = serverConfig.environment == ServerEnvironment.CUSTOM,
                                        onClick = {
                                            serverConfig = serverConfig.copy(environment = ServerEnvironment.CUSTOM)
                                        },
                                        label = { Text("Custom") }
                                    )
                                }
                            }

                            AnimatedVisibility(visible = serverConfig.environment == ServerEnvironment.CUSTOM) {
                                OutlinedTextField(
                                    value = customServerUrl,
                                    onValueChange = { customServerUrl = it },
                                    singleLine = true,
                                    modifier = Modifier.fillMaxWidth(),
                                    label = { Text("URL customizada") },
                                    placeholder = { Text("http://my-computer.local:5041/") }
                                )
                            }

                            Text(
                                "Ativo: ${serverConfig.copy(customUrl = customServerUrl).resolvedBaseUrl()}",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )

                            OutlinedButton(
                                onClick = {
                                    val updatedConfig = serverConfig.copy(customUrl = customServerUrl)
                                    UserSettings.setServerConfig(context, updatedConfig)
                                    vm.applyServerBaseUrl(updatedConfig.resolvedBaseUrl())
                                },
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text("Aplicar servidor")
                            }

                            HorizontalDivider()
                            SettingsSectionHeader("Water Mode", Icons.Filled.Add)
                            Text("Water Mode", style = MaterialTheme.typography.titleMedium)
                            Surface(
                                modifier = Modifier.fillMaxWidth(),
                                shape = MaterialTheme.shapes.medium,
                                color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
                            ) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(horizontal = 12.dp, vertical = 10.dp),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text("Lembretes de hidratação", style = MaterialTheme.typography.titleMedium)
                                        Text(
                                            "Notificações locais independentes das tarefas.",
                                            style = MaterialTheme.typography.bodySmall,
                                            color = MaterialTheme.colorScheme.onSurfaceVariant
                                        )
                                    }
                                    Switch(
                                        checked = waterModeConfig.enabled,
                                        onCheckedChange = { enabled ->
                                            val now = System.currentTimeMillis()
                                            persistWaterModeConfig(
                                                waterModeConfig.copy(
                                                    enabled = enabled,
                                                    lastDrinkAtMillis = if (enabled && !waterModeConfig.enabled) now else waterModeConfig.lastDrinkAtMillis,
                                                    lastReminderAtMillis = if (enabled && !waterModeConfig.enabled) 0L else waterModeConfig.lastReminderAtMillis,
                                                    snoozedUntilMillis = if (enabled) waterModeConfig.snoozedUntilMillis else 0L,
                                                    pausedUntilMillis = if (enabled) waterModeConfig.pausedUntilMillis else 0L
                                                )
                                            )
                                        }
                                    )
                                }
                            }

                            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                items(listOf(30, 45, 60, 90, 120)) { interval ->
                                    FilterChip(
                                        selected = waterModeConfig.intervalMinutes == interval,
                                        onClick = {
                                            persistWaterModeConfig(waterModeConfig.copy(intervalMinutes = interval))
                                        },
                                        label = { Text("$interval min") }
                                    )
                                }
                            }

                            TimePickerField(
                                label = "Início da janela",
                                hour = waterModeConfig.startHour,
                                minute = waterModeConfig.startMinute,
                                onTimeSelected = { hour, minute ->
                                    persistWaterModeConfig(
                                        waterModeConfig.copy(startHour = hour, startMinute = minute)
                                    )
                                }
                            )
                            TimePickerField(
                                label = "Fim da janela",
                                hour = waterModeConfig.endHour,
                                minute = waterModeConfig.endMinute,
                                onTimeSelected = { hour, minute ->
                                    persistWaterModeConfig(
                                        waterModeConfig.copy(endHour = hour, endMinute = minute)
                                    )
                                }
                            )

                            ElevatedButton(
                                onClick = {
                                    UserSettings.recordWaterDrankNow(context)
                                    waterModeConfig = UserSettings.getWaterModeConfig(context)
                                    waterScheduler.reschedule()
                                },
                                modifier = Modifier.fillMaxWidth(),
                                enabled = waterModeConfig.enabled
                            ) {
                                Text("Bebi água agora")
                            }

                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                OutlinedButton(
                                    onClick = {
                                        UserSettings.snoozeWaterMode(context, 10)
                                        waterModeConfig = UserSettings.getWaterModeConfig(context)
                                        waterScheduler.reschedule()
                                    },
                                    modifier = Modifier.weight(1f),
                                    enabled = waterModeConfig.enabled
                                ) {
                                    Text("Adiar 10 min")
                                }
                                OutlinedButton(
                                    onClick = {
                                        UserSettings.pauseWaterMode(context, 1)
                                        waterModeConfig = UserSettings.getWaterModeConfig(context)
                                        waterScheduler.reschedule()
                                    },
                                    modifier = Modifier.weight(1f),
                                    enabled = waterModeConfig.enabled
                                ) {
                                    Text("Pausar 1 h")
                                }
                            }
                        }
                    }
                }
            }
        ) {
        androidx.compose.runtime.CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
        Scaffold(snackbarHost = { SnackbarHost(snackbarHostState) }) { innerPadding ->
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(
                        Brush.verticalGradient(
                            listOf(
                                MaterialTheme.colorScheme.primary.copy(alpha = 0.12f),
                                MaterialTheme.colorScheme.surface
                            )
                        )
                    )
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null,
                        onClick = {
                            actionTaskId = null
                        }
                    )
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(innerPadding)
                        .padding(horizontal = 16.dp, vertical = 20.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text("Lembrei", style = MaterialTheme.typography.headlineMedium)
                        IconButton(onClick = { scope.launch { drawerState.open() } }) {
                            Icon(Icons.Filled.Settings, contentDescription = "Configurações")
                        }
                    }

                    ServerStatusBanner(
                        status = serverStatus,
                        hostLabel = serverHostLabel(serverConfig.copy(customUrl = customServerUrl).resolvedBaseUrl())
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        FilledTonalButton(
                            onClick = { showCreateDialog = true },
                            modifier = Modifier.weight(1f)
                        ) {
                            Icon(Icons.Filled.Add, contentDescription = null)
                            Spacer(modifier = Modifier.padding(horizontal = 4.dp))
                            Text("Novo lembrete")
                        }

                        OutlinedButton(onClick = { vm.syncNow() }) {
                            Text("Sincronizar")
                        }
                    }

                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth()
                            .pullRefresh(pullRefreshState)
                    ) {
                        LazyColumn(
                            modifier = Modifier.fillMaxSize(),
                            verticalArrangement = Arrangement.spacedBy(10.dp),
                            contentPadding = PaddingValues(bottom = 24.dp)
                        ) {
                            item {
                                SectionHeader(
                                    title = "Pendentes",
                                    expanded = showPending,
                                    onToggle = {
                                        showPending = !showPending
                                        actionTaskId = null
                                    }
                                )
                            }

                            if (showPending) {
                                items(pendingTasks, key = { it.id }) { task ->
                                    TaskRow(
                                        task = task,
                                        vm = vm,
                                        serverStatus = serverStatus,
                                        isCompleted = false,
                                        isEditing = editingTaskId == task.id,
                                        isActionsVisible = actionTaskId == task.id,
                                        onToggleActions = {
                                            actionTaskId = if (actionTaskId == task.id) null else task.id
                                        },
                                        onDismissActions = {
                                            if (actionTaskId == task.id) actionTaskId = null
                                        },
                                        onStartEdit = {
                                            editingTaskId = task.id
                                            actionTaskId = null
                                        },
                                        onStopEdit = {
                                            if (editingTaskId == task.id) {
                                                editingTaskId = null
                                            }
                                        },
                                        onComplete = { vm.completeTask(task.id) },
                                        onUncomplete = null,
                                        onDelete = {
                                            vm.deleteTask(task.id)
                                            if (editingTaskId == task.id) {
                                                editingTaskId = null
                                            }
                                            if (actionTaskId == task.id) {
                                                actionTaskId = null
                                            }
                                        }
                                    )
                                }
                            }

                            item {
                                SectionHeader(
                                    title = "Concluídos",
                                    expanded = showCompleted,
                                    onToggle = {
                                        showCompleted = !showCompleted
                                        actionTaskId = null
                                    }
                                )
                            }

                            if (showCompleted) {
                                items(completedTasks, key = { it.id }) { task ->
                                    TaskRow(
                                        task = task,
                                        vm = vm,
                                        serverStatus = serverStatus,
                                        isCompleted = true,
                                        isEditing = editingTaskId == task.id,
                                        isActionsVisible = actionTaskId == task.id,
                                        onToggleActions = {
                                            actionTaskId = if (actionTaskId == task.id) null else task.id
                                        },
                                        onDismissActions = {
                                            if (actionTaskId == task.id) actionTaskId = null
                                        },
                                        onStartEdit = {
                                            editingTaskId = task.id
                                            actionTaskId = null
                                        },
                                        onStopEdit = {
                                            if (editingTaskId == task.id) {
                                                editingTaskId = null
                                            }
                                        },
                                        onComplete = {},
                                        onUncomplete = { vm.uncompleteTask(task.id) },
                                        onDelete = {
                                            vm.deleteTask(task.id)
                                            if (editingTaskId == task.id) {
                                                editingTaskId = null
                                            }
                                            if (actionTaskId == task.id) {
                                                actionTaskId = null
                                            }
                                        }
                                    )
                                }
                            }
                        }

                        PullRefreshIndicator(
                            refreshing = isSyncing,
                            state = pullRefreshState,
                            modifier = Modifier.align(Alignment.TopCenter)
                        )
                    }
                }
            }

            if (showCreateDialog) {
                ReminderCreateDialog(
                    title = title,
                    onTitleChange = {
                        title = it
                        if (it.isNotBlank()) {
                            isCreateTitleError = false
                        }
                    },
                    isTitleError = isCreateTitleError,
                    frequency = frequency,
                    onFrequencyChange = { frequency = it },
                    temporaryDateEpochMillis = temporaryDateEpochMillis,
                    onTemporaryDateChange = { temporaryDateEpochMillis = it },
                    selectedWeekdays = selectedWeekdays,
                    onWeekdaysChange = { selectedWeekdays = it },
                    dueHour = dueHour,
                    dueMinute = dueMinute,
                    onTimeSelected = { h, m ->
                        dueHour = h
                        dueMinute = m
                    },
                    soundUri = soundUri,
                    onSoundUriChange = { soundUri = it },
                    alarmMode = alarmMode,
                    onAlarmModeChange = { alarmMode = it },
                    onDismiss = { showCreateDialog = false },
                    onCreate = {
                        if (title.isBlank()) {
                            isCreateTitleError = true
                            return@ReminderCreateDialog
                        }

                        if (frequency == ReminderFrequency.FREQUENT && selectedWeekdays.isEmpty()) {
                            return@ReminderCreateDialog
                        }

                        if (frequency == ReminderFrequency.FREQUENT) {
                            vm.createFrequentTask(
                                title = title.trim(),
                                weekdays = selectedWeekdays,
                                hour = dueHour,
                                minute = dueMinute,
                                soundUri = soundUri.ifBlank { null },
                                alarmMode = alarmMode
                            )
                        } else {
                            vm.createTemporaryTask(
                                title = title.trim(),
                                dueEpochMillis = combineDateAndTime(temporaryDateEpochMillis, dueHour, dueMinute),
                                soundUri = soundUri.ifBlank { null },
                                alarmMode = alarmMode
                            )
                        }

                        title = ""
                        soundUri = ""
                        alarmMode = false
                        isCreateTitleError = false
                        selectedWeekdays = setOf(LocalDate.now().dayOfWeek.value)
                        showCreateDialog = false
                    }
                )
            }
        }
        }
        }
    }
}

@Composable
private fun ReminderCreateDialog(
    title: String,
    onTitleChange: (String) -> Unit,
    isTitleError: Boolean,
    frequency: ReminderFrequency,
    onFrequencyChange: (ReminderFrequency) -> Unit,
    temporaryDateEpochMillis: Long,
    onTemporaryDateChange: (Long) -> Unit,
    selectedWeekdays: Set<Int>,
    onWeekdaysChange: (Set<Int>) -> Unit,
    dueHour: Int,
    dueMinute: Int,
    onTimeSelected: (Int, Int) -> Unit,
    soundUri: String,
    onSoundUriChange: (String) -> Unit,
    alarmMode: Boolean,
    onAlarmModeChange: (Boolean) -> Unit,
    onDismiss: () -> Unit,
    onCreate: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Novo lembrete") },
        text = {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 460.dp)
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                OutlinedTextField(
                    value = title,
                    onValueChange = onTitleChange,
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text("Título") },
                    isError = isTitleError,
                    singleLine = true
                )

                FrequencyPicker(selected = frequency, onSelected = onFrequencyChange)

                if (frequency == ReminderFrequency.TEMPORARY) {
                    DatePickerField(
                        label = "Data",
                        dateEpochMillis = temporaryDateEpochMillis,
                        onDateSelected = onTemporaryDateChange
                    )
                } else {
                    WeekdayPicker(
                        selectedDays = selectedWeekdays,
                        onChanged = onWeekdaysChange
                    )
                }

                TimePickerField(
                    label = "Horário",
                    hour = dueHour,
                    minute = dueMinute,
                    onTimeSelected = onTimeSelected
                )

                OutlinedTextField(
                    value = soundUri,
                    onValueChange = onSoundUriChange,
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text("Som da notificação (opcional)") },
                    singleLine = true
                )

                Surface(
                    modifier = Modifier.fillMaxWidth(),
                    shape = MaterialTheme.shapes.medium,
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text("Modo alarme", style = MaterialTheme.typography.titleSmall)
                            Text(
                                "Usa alarme real do celular (toque contínuo até parar/adiar).",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                        Switch(checked = alarmMode, onCheckedChange = onAlarmModeChange)
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onCreate) {
                Text("Criar")
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancelar")
            }
        }
    )
}

@Composable
private fun ReminderEditDialog(
    title: String,
    onTitleChange: (String) -> Unit,
    isTitleError: Boolean,
    frequency: ReminderFrequency,
    onFrequencyChange: (ReminderFrequency) -> Unit,
    temporaryDateEpochMillis: Long,
    onTemporaryDateChange: (Long) -> Unit,
    weekdays: Set<Int>,
    onWeekdaysChange: (Set<Int>) -> Unit,
    dueHour: Int,
    dueMinute: Int,
    onTimeSelected: (Int, Int) -> Unit,
    soundUri: String,
    onSoundUriChange: (String) -> Unit,
    alarmMode: Boolean,
    onAlarmModeChange: (Boolean) -> Unit,
    onDismiss: () -> Unit,
    onSave: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Editar lembrete") },
        text = {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 460.dp)
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                OutlinedTextField(
                    value = title,
                    onValueChange = onTitleChange,
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text("Título") },
                    isError = isTitleError,
                    singleLine = true
                )

                FrequencyPicker(selected = frequency, onSelected = onFrequencyChange)

                if (frequency == ReminderFrequency.TEMPORARY) {
                    DatePickerField(
                        label = "Data",
                        dateEpochMillis = temporaryDateEpochMillis,
                        onDateSelected = onTemporaryDateChange
                    )
                } else {
                    WeekdayPicker(
                        selectedDays = weekdays,
                        onChanged = onWeekdaysChange
                    )
                }

                TimePickerField(
                    label = "Horário",
                    hour = dueHour,
                    minute = dueMinute,
                    onTimeSelected = onTimeSelected
                )

                OutlinedTextField(
                    value = soundUri,
                    onValueChange = onSoundUriChange,
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text("Som da notificação (opcional)") },
                    singleLine = true
                )

                Surface(
                    modifier = Modifier.fillMaxWidth(),
                    shape = MaterialTheme.shapes.medium,
                    color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text("Modo alarme", style = MaterialTheme.typography.titleSmall)
                            Text(
                                "Usa alarme real do celular (toque contínuo até parar/adiar).",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant
                            )
                        }
                        Switch(checked = alarmMode, onCheckedChange = onAlarmModeChange)
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onSave) {
                Text("Salvar")
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancelar")
            }
        }
    )
}

@Composable
private fun SettingsSectionHeader(
    title: String,
    icon: ImageVector
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Icon(icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary)
        Text(title, style = MaterialTheme.typography.titleMedium)
    }
}

@Composable
private fun SectionHeader(
    title: String,
    expanded: Boolean,
    onToggle: () -> Unit
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 8.dp)
            .clickable(onClick = onToggle),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(title, style = MaterialTheme.typography.titleLarge)
        Icon(
            imageVector = if (expanded) Icons.Filled.ExpandLess else Icons.Filled.ExpandMore,
            contentDescription = null
        )
    }
}

@Composable
private fun ServerStatusBanner(status: ServerStatus, hostLabel: String) {
    val text = when (status) {
        ServerStatus.Checking -> "Verificando conexão com o servidor ($hostLabel)..."
        ServerStatus.Connected -> "Servidor conectado ($hostLabel)"
        ServerStatus.Unreachable -> "Servidor indisponível ($hostLabel). Funcionando offline."
    }

    val bgColor = when (status) {
        ServerStatus.Checking -> MaterialTheme.colorScheme.secondaryContainer
        ServerStatus.Connected -> Color(0xFFD9F8E2)
        ServerStatus.Unreachable -> MaterialTheme.colorScheme.errorContainer
    }

    val fgColor = when (status) {
        ServerStatus.Checking -> MaterialTheme.colorScheme.onSecondaryContainer
        ServerStatus.Connected -> Color(0xFF0A5C2A)
        ServerStatus.Unreachable -> MaterialTheme.colorScheme.onErrorContainer
    }

    Surface(
        modifier = Modifier.fillMaxWidth(),
        color = bgColor,
        shape = MaterialTheme.shapes.small
    ) {
        Text(
            text = text,
            color = fgColor,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
            style = MaterialTheme.typography.bodySmall
        )
    }
}

private fun serverHostLabel(baseUrl: String): String {
    val host = runCatching { URI(baseUrl).host.orEmpty() }.getOrDefault("").trim()
    if (host.isEmpty()) {
        return baseUrl
    }
    return when (host) {
        "127.0.0.1", "::1" -> "localhost"
        else -> host
    }
}

@Composable
private fun TaskRow(
    task: TaskEntity,
    vm: MainViewModel,
    serverStatus: ServerStatus,
    isCompleted: Boolean,
    isEditing: Boolean,
    isActionsVisible: Boolean,
    onToggleActions: () -> Unit,
    onDismissActions: () -> Unit,
    onStartEdit: () -> Unit,
    onStopEdit: () -> Unit,
    onComplete: () -> Unit,
    onUncomplete: (() -> Unit)?,
    onDelete: () -> Unit
) {
    var showDeleteConfirm by rememberSaveable(task.id) { mutableStateOf(false) }
    var title by remember(task.id) { mutableStateOf(task.title) }
    var isTitleError by rememberSaveable(task.id) { mutableStateOf(false) }
    var weekdays by remember(task.id) { mutableStateOf(emptySet<Int>()) }
    var dueHour by remember(task.id) { mutableStateOf(0) }
    var dueMinute by remember(task.id) { mutableStateOf(0) }
    var frequency by remember(task.id) {
        mutableStateOf(
            if (task.reminderType == REMINDER_TYPE_FREQUENT) {
                ReminderFrequency.FREQUENT
            } else {
                ReminderFrequency.TEMPORARY
            }
        )
    }
    var temporaryDateEpochMillis by remember(task.id) { mutableStateOf(task.dueDateEpochMillis) }
    var soundUri by remember(task.id) { mutableStateOf(task.notificationSoundUri.orEmpty()) }
    var alarmMode by remember(task.id) { mutableStateOf(task.alarmMode) }
    val isOverdue = !isCompleted && task.dueDateEpochMillis < System.currentTimeMillis()
    val overdueColor = MaterialTheme.colorScheme.error

    LaunchedEffect(task.id, task.updatedAtEpochMillis, task.title, task.dueDateEpochMillis) {
        val (hour, minute) = vm.extractDueTime(task)
        dueHour = hour
        dueMinute = minute
        weekdays = vm.extractWeekdays(task)
        frequency = if (task.reminderType == REMINDER_TYPE_FREQUENT) {
            ReminderFrequency.FREQUENT
        } else {
            ReminderFrequency.TEMPORARY
        }
        temporaryDateEpochMillis = task.dueDateEpochMillis
        title = task.title
        soundUri = task.notificationSoundUri.orEmpty()
        alarmMode = task.alarmMode
    }

    val cancelEditing: () -> Unit = {
        title = task.title
        soundUri = task.notificationSoundUri.orEmpty()
        val (hour, minute) = vm.extractDueTime(task)
        dueHour = hour
        dueMinute = minute
        weekdays = vm.extractWeekdays(task)
        frequency = if (task.reminderType == REMINDER_TYPE_FREQUENT) {
            ReminderFrequency.FREQUENT
        } else {
            ReminderFrequency.TEMPORARY
        }
        temporaryDateEpochMillis = task.dueDateEpochMillis
        isTitleError = false
        alarmMode = task.alarmMode
        onStopEdit()
    }

    ElevatedCard(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onToggleActions),
        colors = CardDefaults.elevatedCardColors(containerColor = MaterialTheme.colorScheme.surface),
        elevation = CardDefaults.cardElevation(defaultElevation = 1.dp)
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        task.title,
                        style = MaterialTheme.typography.titleMedium,
                        maxLines = 1,
                        color = if (isOverdue) overdueColor else MaterialTheme.colorScheme.onSurface
                    )
                    Text(
                        text = if (isCompleted) {
                            nextNotificationText(task.dueDateEpochMillis)
                        } else if (frequency == ReminderFrequency.FREQUENT) {
                            "${String.format(Locale.getDefault(), "%02d:%02d", dueHour, dueMinute)} - ${weekdayLabel(weekdays)}"
                        } else {
                            humanDueLabel(task.dueDateEpochMillis)
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = if (isOverdue) overdueColor else MaterialTheme.colorScheme.onSurfaceVariant
                    )
                }

                if (isCompleted) {
                    Text(
                        "Concluido",
                        style = MaterialTheme.typography.labelSmall,
                        modifier = Modifier.padding(end = 6.dp)
                    )
                } else {
                    val syncIcon = when {
                        serverStatus != ServerStatus.Connected -> Icons.Filled.CloudOff
                        task.dirty -> Icons.Filled.CloudUpload
                        else -> Icons.Filled.CloudDone
                    }
                    val syncTint = when {
                        serverStatus != ServerStatus.Connected -> MaterialTheme.colorScheme.outline
                        task.dirty -> Color(0xFFE67E22)
                        else -> Color(0xFF0A8F4D)
                    }
                    val syncDescription = when {
                        serverStatus != ServerStatus.Connected -> "Offline"
                        task.dirty -> "Nao sincronizado"
                        else -> "Sincronizado"
                    }

                    Icon(
                        imageVector = syncIcon,
                        contentDescription = syncDescription,
                        tint = syncTint,
                        modifier = Modifier
                            .padding(end = 6.dp)
                            .size(18.dp)
                    )
                }

                if (!isCompleted) {
                    FilledTonalButton(
                        onClick = onComplete,
                        shape = CircleShape,
                        modifier = Modifier.size(40.dp),
                        contentPadding = PaddingValues(0.dp)
                    ) {
                        Icon(Icons.Filled.Check, contentDescription = "Concluir lembrete")
                    }
                }
            }

            AnimatedVisibility(visible = isActionsVisible) {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = {
                        if (isEditing) {
                            cancelEditing()
                        } else {
                            onStartEdit()
                        }
                        onDismissActions()
                    }, modifier = Modifier.fillMaxWidth()) {
                        Icon(Icons.Filled.Edit, contentDescription = null)
                        Spacer(modifier = Modifier.padding(horizontal = 4.dp))
                        Text(if (isEditing) "Fechar edição" else "Editar")
                    }

                    if (isCompleted && onUncomplete != null) {
                        OutlinedButton(onClick = {
                            onUncomplete()
                            onDismissActions()
                        }, modifier = Modifier.fillMaxWidth()) {
                            Icon(Icons.Filled.Check, contentDescription = null)
                            Spacer(modifier = Modifier.padding(horizontal = 4.dp))
                            Text("Descompletar")
                        }
                    }

                    OutlinedButton(
                        onClick = { showDeleteConfirm = true },
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Icon(Icons.Filled.Delete, contentDescription = null)
                        Spacer(modifier = Modifier.padding(horizontal = 4.dp))
                        Text("Remover")
                    }
                }
            }
        }
    }

    if (isEditing) {
        ReminderEditDialog(
            title = title,
            onTitleChange = {
                title = it
                if (it.isNotBlank()) {
                    isTitleError = false
                }
            },
            isTitleError = isTitleError,
            frequency = frequency,
            onFrequencyChange = { frequency = it },
            temporaryDateEpochMillis = temporaryDateEpochMillis,
            onTemporaryDateChange = { temporaryDateEpochMillis = it },
            weekdays = weekdays,
            onWeekdaysChange = { weekdays = it },
            dueHour = dueHour,
            dueMinute = dueMinute,
            onTimeSelected = { h, m ->
                dueHour = h
                dueMinute = m
            },
            soundUri = soundUri,
            onSoundUriChange = { soundUri = it },
            alarmMode = alarmMode,
            onAlarmModeChange = { alarmMode = it },
            onDismiss = {
                cancelEditing()
                onDismissActions()
            },
            onSave = {
                if (title.isBlank()) {
                    isTitleError = true
                    return@ReminderEditDialog
                }

                vm.updateTask(
                    task = task,
                    title = title.trim(),
                    frequency = frequency,
                    dateEpochMillis = temporaryDateEpochMillis,
                    dueHour = dueHour,
                    dueMinute = dueMinute,
                    soundUri = soundUri.ifBlank { null },
                    alarmMode = alarmMode,
                    weekdays = if (frequency == ReminderFrequency.FREQUENT) weekdays else null
                )
                isTitleError = false
                onStopEdit()
                onDismissActions()
            }
        )
    }

    if (showDeleteConfirm) {
        AlertDialog(
            onDismissRequest = { showDeleteConfirm = false },
            title = { Text("Remover lembrete") },
            text = { Text("Tem certeza que deseja remover este lembrete?") },
            confirmButton = {
                TextButton(onClick = {
                    showDeleteConfirm = false
                    onDelete()
                    onStopEdit()
                    onDismissActions()
                }) {
                    Text("Remover")
                }
            },
            dismissButton = {
                TextButton(onClick = { showDeleteConfirm = false }) {
                    Text("Cancelar")
                }
            }
        )
    }
}

@Composable
private fun FrequencyPicker(
    selected: ReminderFrequency,
    onSelected: (ReminderFrequency) -> Unit
) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        FilterChip(
            selected = selected == ReminderFrequency.TEMPORARY,
            onClick = { onSelected(ReminderFrequency.TEMPORARY) },
            label = { Text("Temporario") }
        )

        FilterChip(
            selected = selected == ReminderFrequency.FREQUENT,
            onClick = { onSelected(ReminderFrequency.FREQUENT) },
            label = { Text("Frequente") }
        )
    }
}

@Composable
private fun WeekdayPicker(
    selectedDays: Set<Int>,
    onChanged: (Set<Int>) -> Unit
) {
    val labels = listOf("D" to 7, "S" to 1, "T" to 2, "Q" to 3, "Q" to 4, "S" to 5, "S" to 6)

    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text("Dias da semana", style = MaterialTheme.typography.labelMedium)
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            labels.forEach { (label, value) ->
                FilterChip(
                    selected = value in selectedDays,
                    modifier = Modifier.size(36.dp),
                    shape = CircleShape,
                    onClick = {
                        onChanged(
                            if (value in selectedDays) selectedDays - value else selectedDays + value
                        )
                    },
                    label = { Text(label) }
                )
            }
        }
    }
}

@Composable
private fun DatePickerField(
    label: String,
    dateEpochMillis: Long,
    onDateSelected: (Long) -> Unit
) {
    val context = LocalContext.current
    val localDate = Instant.ofEpochMilli(dateEpochMillis)
        .atZone(ZoneId.systemDefault())
        .toLocalDate()

    val text = localDate.format(DateTimeFormatter.ofPattern("dd/MM/yyyy"))

    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = MaterialTheme.shapes.medium,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column {
                Text(label, style = MaterialTheme.typography.labelMedium)
                Text(text, style = MaterialTheme.typography.titleMedium)
            }

            OutlinedButton(onClick = {
                DatePickerDialog(
                    context,
                    { _, year, month, dayOfMonth ->
                        val picked = LocalDate.of(year, month + 1, dayOfMonth)
                            .atStartOfDay(ZoneId.systemDefault())
                            .toInstant()
                            .toEpochMilli()
                        onDateSelected(picked)
                    },
                    localDate.year,
                    localDate.monthValue - 1,
                    localDate.dayOfMonth
                ).show()
            }) {
                Text("Selecionar")
            }
        }
    }
}

@Composable
private fun TimePickerField(
    label: String,
    hour: Int,
    minute: Int,
    onTimeSelected: (Int, Int) -> Unit
) {
    val context = LocalContext.current
    val timeText = remember(hour, minute) {
        String.format(Locale.getDefault(), "%02d:%02d", hour, minute)
    }

    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = MaterialTheme.shapes.medium,
        color = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.45f)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column {
                Text(label, style = MaterialTheme.typography.labelMedium)
                Text(timeText, style = MaterialTheme.typography.titleMedium)
            }

            OutlinedButton(onClick = {
                TimePickerDialog(
                    context,
                    { _, selectedHour, selectedMinute ->
                        onTimeSelected(selectedHour, selectedMinute)
                    },
                    hour,
                    minute,
                    true
                ).show()
            }) {
                Text("Selecionar")
            }
        }
    }
}

private fun hasNotificationPermission(context: Context): Boolean {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
        return true
    }

    return ContextCompat.checkSelfPermission(
        context,
        Manifest.permission.POST_NOTIFICATIONS
    ) == PackageManager.PERMISSION_GRANTED
}

private fun isExactAlarmAllowed(context: Context): Boolean {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
        return true
    }

    val alarmManager = context.getSystemService(AlarmManager::class.java)
    return alarmManager?.canScheduleExactAlarms() == true
}

private fun openExactAlarmSettings(context: Context) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
        return
    }

    val exactAlarmIntent = Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM).apply {
        data = Uri.parse("package:${context.packageName}")
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    }

    val appDetailsIntent = Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS).apply {
        data = Uri.parse("package:${context.packageName}")
        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    }

    runCatching {
        context.startActivity(exactAlarmIntent)
    }.recoverCatching {
        context.startActivity(appDetailsIntent)
    }.onFailure {
        if (it !is ActivityNotFoundException) {
            context.startActivity(appDetailsIntent)
        }
    }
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

private fun weekdayLabel(days: Set<Int>): String {
    if (days.isEmpty()) {
        return "Sem dias"
    }

    val labels = mapOf(1 to "Seg", 2 to "Ter", 3 to "Qua", 4 to "Qui", 5 to "Sex", 6 to "Sab", 7 to "Dom")
    return days.sorted().joinToString("/") { labels[it] ?: it.toString() }
}

private fun humanDueLabel(dueEpochMillis: Long): String {
    val locale = Locale("pt", "BR")
    val zoned = Instant.ofEpochMilli(dueEpochMillis).atZone(ZoneId.systemDefault())
    val dueDate = zoned.toLocalDate()
    val today = LocalDate.now()
    val dayDelta = ChronoUnit.DAYS.between(today, dueDate)
    val time = zoned.format(DateTimeFormatter.ofPattern("HH:mm"))

    return when {
        dayDelta == 0L -> "Hoje $time"
        dayDelta == 1L -> "Amanha $time"
        dayDelta in 2L..6L -> {
            val weekday = dueDate.dayOfWeek.getDisplayName(TextStyle.FULL, locale)
            weekday.replaceFirstChar { if (it.isLowerCase()) it.titlecase(locale) else it.toString() } + " $time"
        }
        else -> zoned.format(DateTimeFormatter.ofPattern("dd/MM/yyyy HH:mm"))
    }
}

private fun nextNotificationText(nextEpochMillis: Long): String {
    val now = Instant.now()
    val next = Instant.ofEpochMilli(nextEpochMillis)
    val minutes = now.until(next, ChronoUnit.MINUTES)

    if (minutes <= 0L) {
        return "Agora"
    }
    if (minutes < 60L) {
        return "Em ${minutes} min"
    }

    val hours = now.until(next, ChronoUnit.HOURS)
    if (hours < 24L) {
        return "Em ${hours} h"
    }

    val days = now.until(next, ChronoUnit.DAYS)
    val remainingHours = (hours - (days * 24)).coerceAtLeast(0)
    return if (remainingHours > 0) {
        "Em ${days} ${if (days == 1L) "dia" else "dias"} e ${remainingHours} h"
    } else {
        "Em ${days} ${if (days == 1L) "dia" else "dias"}"
    }
}

private fun vibrationLabel(level: Int): String {
    return when (level.coerceIn(0, 3)) {
        0 -> "Sem vibração"
        1 -> "Vibração baixa"
        2 -> "Vibração média"
        else -> "Vibração alta"
    }
}

private fun previewVibration(context: Context, level: Int) {
    NotificationCenter.vibrateNow(context, level)
}
