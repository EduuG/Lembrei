# Lembrei.Android

Android client for the Lembrei project.

## Stack

- Kotlin
- Jetpack Compose
- Room
- WorkManager
- Retrofit + Moshi

## Notes

- The default sync target is the Android emulator host: `http://10.0.2.2:5041/`.
- On a physical device, open the app settings and change the server URL to your machine's LAN IP.
- Tasks are stored locally first and synchronized afterwards.

## Build

Open this directory in Android Studio and let Gradle sync the project.

To generate a debug APK from the terminal:

```bash
./gradlew :app:assembleDebug
```
