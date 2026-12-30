#pragma once

#include <QString>
#include <QStringList>

namespace Zalos::Core::Platform {
class FilePicker;
class DesktopNotifications;
}

namespace Zalos::Core::Platform::Android {

/**
 * Registers the Java→C++ native callbacks (file picker results, notification
 * actions/permissions) and exposes the C++→Java helpers behind PlatformBridge.
 * Call init() once after the QGuiApplication exists; Qt runs its event loop on
 * the Android UI thread, so the Java callbacks can touch QObjects directly.
 */
void initBridge();

// ---- notifications ----
void ensureNotificationChannels();
void showNotification(uint id, const QString& title, const QString& body, const QString& channel,
                      const QList<QPair<QString, QString>>& actions,
                      bool inlineReply = false, const QString& replyPlaceholder = QString());
void cancelNotification(uint id);
void cancelAllNotifications();
void requestNotificationPermission();

// ---- file picker ----
// Starts the SAF picker; the result arrives via FilePicker's request registry.
void pickFiles(uint requestId, const QStringList& mimeTypes, bool multiple, bool save,
               const QString& suggestedName);

// ---- system sounds ----
struct SystemSound {
    QString title;
    QString uri; // content://
};
QList<SystemSound> listSystemSounds(bool ringtone);
void playSystemSound(const QString& contentUri);
void stopSystemSound();

// ---- permissions ----
void requestMicPermission();

// True while the activity is paused (app in background) — the Android
// replacement for the desktop "window not focused" notification gate.
bool appBackgrounded();

// ---- background service / audio routing ----
void startBackgroundService();
void stopBackgroundService();
void setSpeakerphoneOn(bool on);
bool speakerphoneOn();

// ---- save-file write-back / native paths ----
// Copies a finished local file into the SAF document it was saved as.
void writeBackSavedFile(const QString& localPath);
// Pushes a finished photo/video into the shared gallery via MediaStore, so
// saving needs no destination dialog.
bool saveMediaToGallery(const QString& localPath, const QString& displayName);
// App-specific external dir ("" = files root, "Download", "Pictures", ...).
QString externalFilesDir(const QString& type = QString());

// Registration hooks for the implementing classes (defined in android_bridge.cpp).
namespace bridge_internal {
void registerPicker(uint requestId, Platform::FilePicker* picker);
void unregisterPicker(uint requestId);
void setNotificationsInstance(Platform::DesktopNotifications* instance);
} // namespace bridge_internal

} // namespace
