#pragma once
// Small Android-side platform helpers (JNI-backed).
#include <QString>

namespace Zalos::Core::Platform::Android {

bool openPath(const QString& path);
void openUrl(const QString& url);
QString cacheDir();
QString nativeLibraryDir();
void finishActivity();

}
