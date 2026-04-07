# Lembrei.Desktop

Linux desktop client built with Qt Widgets and SQLite.

## Features

- Local task storage
- Periodic sync with the backend
- Temporary and recurring reminders
- Tray notifications
- Pomodoro tools
- Water Mode
- Optional Vigilante integration via an external `vigilante.timer` service

## Requirements

- Qt 6 with `Widgets`, `Sql` and `Network`
- `qmake6`

## Build

```bash
qmake6 LembreiDesktopQt.pro
make -j$(nproc)
./lembrei-desktop
```

## Sync server

- Default URL: `http://127.0.0.1:5041`
- Environment override: `LEMBREI_API_URL=http://YOUR_HOST:5041 ./lembrei-desktop`

The local database is stored under the application's data directory via `QStandardPaths::AppDataLocation`.

## Vigilante

The Vigilante tab is an optional Linux integration.

- It depends on an external `vigilante.timer` systemd unit and helper scripts.
- If the service is not installed, the tab remains visible for context but activation is unavailable.
