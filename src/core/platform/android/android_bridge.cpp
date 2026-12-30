// JNI bridge between the Qt core and PlatformBridge.java. Qt's event loop runs
// on the Android UI thread, so the native callbacks below can dispatch to
// QObjects (FilePicker / DesktopNotifications instances) directly.
#include "android_bridge.h"

#include <QJniEnvironment>

#include <iterator>
#include <QJniObject>
#include <QHash>
#include <QMutex>
#include <QPair>
#include <QUrl>

#include "desktop_notifications.h"
#include "file_picker.h"

#include <jni.h>

namespace Zalos::Core::Platform::Android {

namespace {

using Platform::DesktopNotifications;
using Platform::FilePicker;

constexpr char kBridgeClass[] = "dev/cpfriend1721994/zalos/PlatformBridge";

QMutex s_dispatchMutex;
QHash<uint, FilePicker*> s_pendingPicks;
QHash<QString, QString> s_savedUris; // local cache path -> content:// document (SaveFile)
DesktopNotifications* s_notifications = nullptr; // single instance, set in its ctor

QStringList stringArray(JNIEnv* env, jobjectArray arr) {
    QStringList out;
    if (!arr) return out;
    const jsize count = env->GetArrayLength(arr);
    for (jsize i = 0; i < count; ++i) {
        const jstring jstr = static_cast<jstring>(env->GetObjectArrayElement(arr, i));
        out << QJniObject(jstr).toString();
        env->DeleteLocalRef(jstr);
    }
    return out;
}

// Java: static native void pickResult(int requestId, String[] localPaths,
//                                     String[] contentUris, boolean cancelled)
void nativePickResult(JNIEnv* env, jobject, jint requestId, jobjectArray paths,
                      jobjectArray uris, jboolean cancelled) {
    FilePicker* picker = nullptr;
    {
        const QMutexLocker lock(&s_dispatchMutex);
        picker = s_pendingPicks.take(uint(requestId));
    }
    if (!picker) return;
    const QStringList localPaths = stringArray(env, paths);
    const QStringList contentUriList = stringArray(env, uris);
    QList<QUrl> urls;
    for (int i = 0; i < localPaths.size(); ++i) {
        if (i < contentUriList.size()) s_savedUris.insert(localPaths.at(i), contentUriList.at(i));
        urls << QUrl::fromLocalFile(localPaths.at(i));
    }
    if (cancelled || urls.isEmpty()) picker->androidFinish({});
    else picker->androidFinish(urls);
}

// Java: static native void notifyAction(int id, String action)
void nativeNotifyAction(JNIEnv*, jobject, jint id, jstring action) {
    const QString key = QJniObject(action).toString();
    if (s_notifications) s_notifications->invokeAction(uint(id), key);
}

// Java: static native void notificationPermission(boolean granted)
void nativeNotificationPermission(JNIEnv*, jobject, jboolean) {
    // v1: informational only — showing notifications already handles the
    // revoked case by silently dropping them.
}

// Java: static native void notifyReply(int id, String text)
void nativeNotifyReply(JNIEnv*, jobject, jint id, jstring text) {
    const QString body = QJniObject(text).toString();
    if (s_notifications && !body.isEmpty()) s_notifications->invokeReply(uint(id), body);
}

} // namespace

void initBridge() {
    static bool done = false;
    if (done) return;
    done = true;
    if (!QNativeInterface::QAndroidApplication::context().isValid()) return;
    QJniEnvironment env;
    const JNINativeMethod methods[] = {
        {"pickResult", "(I[Ljava/lang/String;[Ljava/lang/String;Z)V", reinterpret_cast<void*>(nativePickResult)},
        {"notifyAction", "(ILjava/lang/String;)V", reinterpret_cast<void*>(nativeNotifyAction)},
        {"notifyReply", "(ILjava/lang/String;)V", reinterpret_cast<void*>(nativeNotifyReply)},
        {"notificationPermission", "(Z)V", reinterpret_cast<void*>(nativeNotificationPermission)},
    };
    env.registerNativeMethods(kBridgeClass, methods, int(std::size(methods)));
}

// ---- registration hooks used by the implementing classes ---------------------
// Declared in the header so file_picker/desktop_notification implementations
// can reach them.

namespace bridge_internal {

void registerPicker(uint requestId, Platform::FilePicker* picker) {
    const QMutexLocker lock(&s_dispatchMutex);
    s_pendingPicks.insert(requestId, picker);
}

void unregisterPicker(uint requestId) {
    const QMutexLocker lock(&s_dispatchMutex);
    s_pendingPicks.remove(requestId);
}

void setNotificationsInstance(Platform::DesktopNotifications* instance) {
    s_notifications = instance;
}

} // namespace bridge_internal

// ---- C++ → Java -------------------------------------------------------------

void ensureNotificationChannels() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "initNotifications", "()V");
}

void showNotification(uint id, const QString& title, const QString& body, const QString& channel,
                      const QList<QPair<QString, QString>>& actions,
                      bool inlineReply, const QString& replyPlaceholder) {
    qWarning("[zalos] notify: id=%u channel=%s title=%s", id, qPrintable(channel), qPrintable(title));
    QJniObject jTitle = QJniObject::fromString(title);
    QJniObject jBody = QJniObject::fromString(body);
    QJniObject jChannel = QJniObject::fromString(channel);
    QJniEnvironment env;
    jobjectArray jActions = nullptr;
    if (!actions.isEmpty()) {
        const jclass stringClass = env->FindClass("java/lang/String");
        jActions = env->NewObjectArray(jsize(actions.size() * 2), stringClass, nullptr);
        for (int i = 0; i < actions.size(); ++i) {
            const QJniObject key = QJniObject::fromString(actions.at(i).first);
            const QJniObject label = QJniObject::fromString(actions.at(i).second);
            env->SetObjectArrayElement(jActions, jsize(i * 2), key.object<jstring>());
            env->SetObjectArrayElement(jActions, jsize(i * 2 + 1), label.object<jstring>());
        }
        env->DeleteLocalRef(stringClass);
    }
    const QJniObject jPlaceholder = QJniObject::fromString(replyPlaceholder);
    QJniObject::callStaticMethod<void>(kBridgeClass, "showNotification",
                                       "(ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;ZLjava/lang/String;)V",
                                       jint(id), jTitle.object<jstring>(), jBody.object<jstring>(),
                                       jChannel.object<jstring>(), jActions, jboolean(inlineReply),
                                       jPlaceholder.object<jstring>());
    if (jActions) env->DeleteLocalRef(jActions);
}

void cancelNotification(uint id) {
    QJniObject::callStaticMethod<void>(kBridgeClass, "cancelNotification", "(I)V", jint(id));
}

void cancelAllNotifications() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "cancelAllNotifications", "()V");
}

void requestNotificationPermission() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "requestNotificationPermission", "()V");
}

void pickFiles(uint requestId, const QStringList& mimeTypes, bool multiple, bool save,
               const QString& suggestedName) {
    QJniEnvironment env;
    const jclass stringClass = env->FindClass("java/lang/String");
    jobjectArray jMimes = env->NewObjectArray(jsize(mimeTypes.size()), stringClass, nullptr);
    for (int i = 0; i < mimeTypes.size(); ++i) {
        const QJniObject mime = QJniObject::fromString(mimeTypes.at(i));
        env->SetObjectArrayElement(jMimes, jsize(i), mime.object<jstring>());
    }
    env->DeleteLocalRef(stringClass);
    const QJniObject jName = QJniObject::fromString(suggestedName);
    QJniObject::callStaticMethod<void>(kBridgeClass, "pickFiles",
                                       "(I[Ljava/lang/String;ZZLjava/lang/String;)V",
                                       jint(requestId), jMimes, jboolean(multiple),
                                       jboolean(save), jName.object<jstring>());
    env->DeleteLocalRef(jMimes);
}

QList<SystemSound> listSystemSounds(bool ringtone) {
    QList<SystemSound> out;
    QJniEnvironment env;
    const QJniObject result = QJniObject::callStaticMethod<jobjectArray>(
        kBridgeClass, "listSystemSounds", "(Z)[Ljava/lang/String;", jboolean(ringtone));
    const jobjectArray arr = result.object<jobjectArray>();
    if (!arr) return out;
    const jsize count = env->GetArrayLength(arr);
    for (jsize i = 0; i < count; ++i) {
        const jstring jstr = static_cast<jstring>(env->GetObjectArrayElement(arr, i));
        const QString entry = QJniObject(jstr).toString();
        env->DeleteLocalRef(jstr);
        const int sep = entry.indexOf(QChar(0x001F));
        if (sep <= 0) continue;
        out.append({entry.left(sep), entry.mid(sep + 1)});
    }
    env->DeleteLocalRef(arr);
    return out;
}

void playSystemSound(const QString& contentUri) {
    const QJniObject jUri = QJniObject::fromString(contentUri);
    QJniObject::callStaticMethod<void>(kBridgeClass, "playSound", "(Ljava/lang/String;)V",
                                       jUri.object<jstring>());
}

void stopSystemSound() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "stopSound", "()V");
}

bool appBackgrounded() {
    return QJniObject::callStaticMethod<jboolean>(kBridgeClass, "isBackgrounded", "()Z");
}

void startBackgroundService() {
    QJniObject ctx(QNativeInterface::QAndroidApplication::context());
    if (!ctx.isValid()) return;
    QJniObject::callStaticMethod<void>(kBridgeClass, "startForegroundService",
                                       "(Landroid/content/Context;)V", ctx.object<jobject>());
}

void stopBackgroundService() {
    QJniObject ctx(QNativeInterface::QAndroidApplication::context());
    if (!ctx.isValid()) return;
    QJniObject::callStaticMethod<void>(kBridgeClass, "stopForegroundService",
                                       "(Landroid/content/Context;)V", ctx.object<jobject>());
}

void setSpeakerphoneOn(bool on) {
    QJniObject::callStaticMethod<void>(kBridgeClass, "setSpeakerphoneOn", "(Z)V", jboolean(on));
}

bool speakerphoneOn() {
    return QJniObject::callStaticMethod<jboolean>(kBridgeClass, "isSpeakerphoneOn", "()Z");
}

void requestMicPermission() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "requestMicPermission", "()V");
}

void writeBackSavedFile(const QString& localPath) {
    QString uri;
    {
        const QMutexLocker lock(&s_dispatchMutex);
        uri = s_savedUris.take(localPath);
    }
    if (uri.isEmpty()) return; // not a SAF-picked save target
    const QJniObject jPath = QJniObject::fromString(localPath);
    const QJniObject jUri = QJniObject::fromString(uri);
    QJniObject::callStaticMethod<void>(kBridgeClass, "writeBack",
                                       "(Ljava/lang/String;Ljava/lang/String;)V",
                                       jPath.object<jstring>(), jUri.object<jstring>());
}

bool saveMediaToGallery(const QString& localPath, const QString& displayName) {
    const QJniObject jPath = QJniObject::fromString(localPath);
    const QJniObject jName = QJniObject::fromString(displayName);
    return QJniObject::callStaticMethod<jboolean>(kBridgeClass, "saveMediaToGallery",
                                                  "(Ljava/lang/String;Ljava/lang/String;)Z",
                                                  jPath.object<jstring>(), jName.object<jstring>());
}

QString externalFilesDir(const QString& type) {
    const QJniObject jType = QJniObject::fromString(type);
    const QJniObject path = QJniObject::callStaticMethod<jstring>(
        kBridgeClass, "externalFilesDir", "(Ljava/lang/String;)Ljava/lang/String;",
        jType.object<jstring>());
    return path.toString();
}

} // namespace Zalos::Core::Platform::Android
