// Android JNI platform helpers: open files/URLs through the platform Intent
// machinery, resolve writable paths, and expose the external files dir.
#include <QJniEnvironment>
#include <QJniObject>
#include <QCoreApplication>
#include <QDir>
#include <QUrl>

#include "fs/file_utils.h"

namespace Zalos::Core::Platform::Android {

QString jstringToQString(JNIEnv* env, jstring s) {
    if (!env || !s) return {};
    const char* chars = env->GetStringUTFChars(s, nullptr);
    QString str = QString::fromUtf8(chars);
    env->ReleaseStringUTFChars(s, chars);
    return str;
}

// Open a local file with a matching Android activity (photos, videos, pdf...).
bool openPath(const QString& path) {
    QJniObject activity(QNativeInterface::QAndroidApplication::context());
    if (!activity.isValid()) return false;
    QJniObject file = QJniObject::fromString(path);
    // FileProvider-based view intent so media outside app dirs opens too.
    return activity.callMethod<jboolean>("openLocalFile", "(Ljava/lang/String;)Z", file.object<jstring>());
}

void openUrl(const QString& url) {
    QJniObject string = QJniObject::fromString(url);
    QJniObject actionView = QJniObject::getStaticObjectField(
        "android/content/Intent", "ACTION_VIEW", "Ljava/lang/String;");
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)Landroid/net/Uri;",
                      QJniObject::callStaticObjectMethod("android/net/Uri", "parse",
                                                         "(Ljava/lang/String;)Landroid/net/Uri;",
                                                         string.object<jstring>()).object());
    Q_UNUSED(actionView)
    QJniObject activity(QNativeInterface::QAndroidApplication::context());
    if (activity.isValid()) {
        activity.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    }
}

QString cacheDir() {
    QJniObject activity(QNativeInterface::QAndroidApplication::context());
    if (!activity.isValid()) return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QJniObject dir = activity.callObjectMethod("getCacheDir", "()Ljava/io/File;");
    QJniObject path = dir.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;");
    return path.toString();
}

void finishActivity() {
    // QAndroidApplication::context() is not guaranteed to be the activity;
    // MainActivity keeps a static instance and finishes itself.
    QJniObject::callStaticMethod<void>(
        "dev/cpfriend1721994/zalos/MainActivity", "finishApp", "()V");
    QCoreApplication::quit();
}

QString nativeLibraryDir() {
    QJniObject context(QNativeInterface::QAndroidApplication::context());
    if (!context.isValid()) return QString();
    QJniObject appInfo = context.callObjectMethod("getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    QJniObject dir = appInfo.getObjectField("nativeLibraryDir", "Ljava/lang/String;");
    return dir.toString();
}

} // namespace Zalos::Core::Platform::Android
