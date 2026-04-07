# Lembrei

Lembrei is a personal reminders project with three parts:

- `Lembrei.Api`: ASP.NET Core backend with SQLite storage and sync endpoints
- `Lembrei.Android`: Android app built with Kotlin, Compose, Room and WorkManager
- `Lembrei.Desktop`: Linux desktop client built with Qt Widgets and SQLite

The main idea is simple: keep reminders available locally, sync them between clients when a server is available, and layer a few productivity tools on top.

## Project status

This repository is a cleaned public snapshot of a project I still update from time to time.

- Most validation happened on Linux for the desktop app and on Android during local development.
- The backend is self-contained and should be straightforward to run on another machine.
- The desktop app is Linux-focused.
- The Android app works best with an emulator out of the box. On a physical device, the sync URL usually needs to be changed to a LAN address.

## What it includes

- Offline-first task storage on Android and desktop
- Last-write-wins synchronization
- Temporary and recurring reminders
- Local notifications with optional custom sounds
- Pomodoro tools in the desktop client
- Water reminder mode on Android and desktop
- Optional Linux integration with the external `vigilante.timer` service

## Screenshots

### Desktop

![Desktop reminders](./docs/screenshots/desktop-reminders.png)
![Desktop pomodoro](./docs/screenshots/desktop-pomodoro.png)

### Android

<img src="./docs/screenshots/android-app.png" alt="Android app" width="320" />

## Quick start

### Backend

Requirements: .NET 8 SDK

```bash
cd Lembrei.Api
dotnet restore
dotnet run --launch-profile http
```

The API runs on `http://localhost:5041`.

Database location:

- default: `~/.local/share/Lembrei/Api/reminder.db`
- override: set `LEMBREI_API_DB_PATH` to a custom file path

### Desktop

Requirements: Qt 6 with `Widgets`, `Sql` and `Network`, plus `qmake6`

```bash
cd Lembrei.Desktop
qmake6 LembreiDesktopQt.pro
make -j$(nproc)
./lembrei-desktop
```

Default sync URL: `http://127.0.0.1:5041`

Override if needed:

```bash
LEMBREI_API_URL=http://YOUR_HOST:5041 ./lembrei-desktop
```

### Android

Requirements: Android Studio Jellyfish or newer, Android SDK 35

Open `Lembrei.Android` in Android Studio and run the app.

Default sync targets:

- Android emulator: `http://10.0.2.2:5041/`
- Physical device: change the server URL in the app settings to your machine's LAN IP

## Notes

- `Lembrei.Desktop` targets Linux desktop environments.
- `Vigilante` is an optional integration and depends on an external Linux service (`vigilante.timer`) plus helper scripts.
- Notification behavior may vary with the operating system and desktop environment.
