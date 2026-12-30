# Android port — TODO / platform wiring notes

## Wire DBus/tray/portal stubs to real Android counterparts (todo)

The first Android pass compiles desktop DBus surfaces out and replaces them
with no-op Android implementations (`src/core/platform/android/*_android.cpp`).
They must become real implementations via Qt Android (QJniObject /
`QT_ANDROID_...`) and the Android framework APIs:

| Desktop stub (today)            | Android counterpart to wire                                            |
|---------------------------------|-------------------------------------------------------------------------|
| `desktop_notifications` (org.freedesktop.Notifications) | NotificationChannel + NotificationManager via JNI; actions/replies via PendingIntent; POST_NOTIFICATIONS runtime grant |
| `system_tray` (StatusNotifierItem/dbusmenu) | No tray on phones: keep no-op; on Android TV/desktop-mode consider a persistent notification |
| `media_controls` (MPRIS)        | MediaSession / MediaStyle notification from the JNI side               |
| `file_picker` (xdg portal)      | Already QFileDialog (SAF) — replace with Storage Access Framework actions for persisted URI grants |
| `background_portal` (autostart) | AlarmManager exact alarms / battery-optimization exemption intent       |
| `print_portal`                  | Android PrintManager (PrintHelper adapter)                              |
| `portal_screen_cast` (PipeWire) | MediaProjection API (MediaProjectionManager.createScreenCaptureIntent) |
| `browser_session_reader` (kwallet/gnome-keyring) | Not applicable on phones                              |
| `file_utils::openLocalPath` (xdg-open) | Done: MainActivity.openLocalFile via FileProvider                |
| `theme_manager` portal dark/accent | Done partially: Qt styleHints colorScheme; consider Settings.Secure theme + Material You accent via JNI |
| `single_instance` (QLocalSocket)| Keep; plus intent-based launch routing (singleTask already set)          |

Runtime permissions to request before use: RECORD_AUDIO + CAMERA (calls),
POST_NOTIFICATIONS (notifications), READ_MEDIA_* when saving media.

## Call engine on Android (done, pending on-device call test)

- Engines build as `libzalos-call.so`/`libzalos-call-audio.so` in the APK's
  nativeLibraryDir and are exec()'d from there (findEngine + engineEnvironment
  set LD_LIBRARY_PATH/QT_PLUGIN_PATH to that dir).
- Audio: `engines/zcall-cpp/audio/src/android_audio.cpp` AAudio in-process
  backend; `parec`/`pacat` spawns are intercepted in-process via
  `Process::spawnAndroidAudio` (pipe pair + ring buffer), `pulseRunning()`
  returns true.
- Permissions: mic+camera requested once 3s after launch (and notifications);
  re-request hook exists (`Platform::Android::requestMicPermission`).
- Audio routing: earpiece/speaker toggle via AudioManager.setCommunicationDevice
  (call overlay's speaker button on mobile; desktop device pickers hidden).
  QMediaDevices now reports available (the android media plugin ships flat in
  the lib dir — MultimediaSupport::available() special-cases Android).
- Background messaging: ForegroundService (dataSync) started from
  MainActivity.onCreate keeps the process alive out of focus — the Android
  counterpart of the desktop tray; stopped by quitApp. Verified: process
  stays at oom_adj 50 after 90s in background.
- Notification gating: the Qt window stays "focused" in background on
  Android, which silenced all notifications; the gate now uses the activity
  state (onResume/onPause -> PlatformBridge.isBackgrounded).
- Notification actions: Open/Mark-as-read/Answer/Decline route through
  MainActivity intent extras; inline reply via RemoteInput + a broadcast
  receiver -> DesktopNotifications::replied (sends + marks read + clears).
- Screen share: MediaProjection via ScreenShareActivity (consent) ->
  ForegroundService switches to the mediaProjection type -> ImageReader
  RGBA frames -> JNI -> Android PortalScreenCast::frameReady(QImage), same
  signal contract as the desktop PipeWire path.
- Auto-Seen fix: QWindow::visible also stays true in background; the
  unread/unseen logic now uses windowEffectivelyVisible() (activity state).
- Audio subprocess env: the spawned libzalos-call-audio.so links Qt, so
  ZrtcMedia sets LD_LIBRARY_PATH/QT_PLUGIN_PATH from ZCALL_LIB_DIR.
- TODO: verify a real 1:1 call on device (mic pass-through, ringtone, end
  call), notification actions end-to-end, screen share quality/FPS.

## System sound pickers

`SettingsSoundPicker` currently lists only the app-bundled sounds because the
desktop enumeration scans `/usr/share/sounds`/theme sound dirs. On Android,
enumerate via `RingtoneManager` (TYPE_NOTIFICATION / TYPE_RINGTONE) through
JNI and expose the same `title → path` list; `QSoundEffect` can play
`content://` URIs once copied to app cache or played via the platform player.

## Known-good facts (do not re-litigate)

- Bundled OpenSSL must be `libssl_3.so`/`libcrypto_3.so` (see BUNDLED-LIBS.md).
- Window geometry restore must stay disabled on mobile (offset + dead touch).
- Never bind `ListView.section.property` to a changing category.

## App id renames and data migration

- NEVER uninstall the old app before migrating its data: uninstall destroys
  /data/data/<id> and /sdcard/Android/data/<id>. (This already cost us the
  first QR session during the org.blisslabs.zalos -> dev.cpfriend1721994.zalos
  rename on 2026-12-06.)
- Correct order: build+install the NEW id, run migrate-app-data.sh <old> <new>
  (adb root: cp -a, chown to the new uid/gid, restorecon), verify, then
  uninstall the old id.
- Device had TWO launcher icons during the transition (stale
  org.qtproject.example.zalos from the pre-manifest build) — stale installs
  mask fixes; check `adb shell pm list packages | grep zalos` before
  concluding "the fix didn't work".
