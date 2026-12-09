// Android no-op implementations for the freedesktop portals the desktop app
// uses: background autostart, printing, screen cast and desktop-browser
// session import. Kept API-compatible with the desktop classes.
#include "background_portal.h"
#include "browser_session_reader.h"
#include "portal_screen_cast.h"
#include "print_portal.h"

namespace Zalos::Core::Platform {

// ---- BackgroundPortal ------------------------------------------------------

BackgroundPortal::BackgroundPortal(QObject* parent) : QObject(parent) {}

bool BackgroundPortal::inFlatpak() { return false; }

void BackgroundPortal::requestAutostart(bool enable, const QString& reason) {
    Q_UNUSED(reason)
    emit finished(false, enable);
}

void BackgroundPortal::onResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

// ---- BrowserSessionReader --------------------------------------------------

BrowserSessionResult BrowserSessionReader::readSession() {
    return BrowserSessionResult{false, QStringLiteral("not available on this platform"),
                                QString(), QString(), QString(), QJsonArray()};
}

QByteArray BrowserSessionReader::readSafeStorageKey(const QString& appAttr, const QString& folderName) {
    Q_UNUSED(appAttr)
    Q_UNUSED(folderName)
    return {};
}

QByteArray BrowserSessionReader::deriveAesKey(const QByteArray& password) {
    Q_UNUSED(password)
    return {};
}

QByteArray BrowserSessionReader::decryptAesCbc(const QByteArray& key, const QByteArray& ciphertext) {
    Q_UNUSED(key)
    Q_UNUSED(ciphertext)
    return {};
}

QString BrowserSessionReader::findImeiInDir(const QString& storageDir) {
    Q_UNUSED(storageDir)
    return {};
}

QString BrowserSessionReader::extractImeiFromBytes(const QByteArray& data) {
    Q_UNUSED(data)
    return {};
}

} // namespace Zalos::Core::Platform

// ---- PortalScreenCast ------------------------------------------------------
// Android: MediaProjection consent + capture (ScreenShareActivity). Frames
// arrive through the JNI bridge and are dispatched as QImage like the desktop
// PipeWire path.

#include <QJniEnvironment>
#include <QJniObject>
#include <QImage>

#include "android/android_bridge.h"

namespace Zalos::Core::Call {

namespace {
constexpr char kBridgeClass[] = "dev/cpfriend1721994/zalos/PlatformBridge";
PortalScreenCast* s_activeCast = nullptr;

void nativeScreenFrame(JNIEnv* env, jobject, jint width, jint height, jint rowStride, jbyteArray data) {
    if (!s_activeCast || !data) return;
    const jsize size = env->GetArrayLength(data);
    if (size < rowStride * (height - 1) + width * 4) return;
    auto* bytes = static_cast<jbyte*>(env->GetPrimitiveArrayCritical(data, nullptr));
    // RGBA8888 with (possibly padded) stride -> RGB32 owned by the QImage.
    QImage frame(reinterpret_cast<const uchar*>(bytes), width, height,
                 rowStride, QImage::Format_RGBA8888);
    QImage rgb = frame.convertToFormat(QImage::Format_RGB32);
    env->ReleasePrimitiveArrayCritical(data, bytes, JNI_ABORT);
    QMetaObject::invokeMethod(s_activeCast, [cast = s_activeCast, rgb]() {
        emit cast->frameReady(rgb);
    }, Qt::QueuedConnection);
}

void nativeScreenState(JNIEnv*, jobject, jboolean active) {
    PortalScreenCast* cast = s_activeCast;
    if (!cast) return;
    if (active) {
        QMetaObject::invokeMethod(cast, [cast]() { emit cast->started(); }, Qt::QueuedConnection);
    } else {
        QMetaObject::invokeMethod(cast, [cast]() {
            emit cast->cancelled();
        }, Qt::QueuedConnection);
        s_activeCast = nullptr;
    }
}

const JNINativeMethod kScreenMethods[] = {
    {"screenFrame", "(III[B)V", reinterpret_cast<void*>(nativeScreenFrame)},
    {"screenState", "(Z)V", reinterpret_cast<void*>(nativeScreenState)},
};
} // namespace

PortalScreenCast::PortalScreenCast(QObject* parent) : QObject(parent) {}

PortalScreenCast::~PortalScreenCast() {
    if (s_activeCast == this) {
        stop();
        s_activeCast = nullptr;
    }
}

bool PortalScreenCast::pipeWireAvailable() { return true; }

bool PortalScreenCast::available() { return true; }

bool PortalScreenCast::start() {
    if (s_activeCast == this) return true;
    {
        QJniEnvironment env;
        // The screen callbacks live on PlatformBridge next to the others.
        env.registerNativeMethods(kBridgeClass, kScreenMethods, 2);
    }
    s_activeCast = this;
    QJniObject::callStaticMethod<void>(kBridgeClass, "startScreenCapture", "()V");
    return true;
}

void PortalScreenCast::stop() {
    if (s_activeCast != this) return;
    s_activeCast = nullptr;
    QJniObject::callStaticMethod<void>(kBridgeClass, "stopScreenCapture", "()V");
}

QByteArray PortalScreenCast::buildVideoFormatPod() { return {}; }
QByteArray PortalScreenCast::buildBuffersParamPod() { return {}; }

bool PortalScreenCast::parseVideoFormatPod(const void* pod, quint32* formatOut, int* widthOut, int* heightOut) {
    Q_UNUSED(pod)
    Q_UNUSED(formatOut)
    Q_UNUSED(widthOut)
    Q_UNUSED(heightOut)
    return false;
}

QImage PortalScreenCast::convertVideoBuffer(quint32 spaFormat, int width, int height,
                                            const uchar* data, int stride, int size) {
    Q_UNUSED(spaFormat)
    Q_UNUSED(width)
    Q_UNUSED(height)
    Q_UNUSED(data)
    Q_UNUSED(stride)
    Q_UNUSED(size)
    return {};
}

void PortalScreenCast::handleStreamParamChanged(quint32 id, const void* param) {
    Q_UNUSED(id)
    Q_UNUSED(param)
}

void PortalScreenCast::handleStreamStateChanged(int state, const char* error) {
    Q_UNUSED(state)
    Q_UNUSED(error)
}

void PortalScreenCast::handleStreamProcess() {}

void PortalScreenCast::onPortalResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

} // namespace Zalos::Core::Call


namespace Zalos::Core::Platform {

// ---- PrintPortal -----------------------------------------------------------

PrintPortal::PrintPortal(QObject* parent) : QObject(parent) {}
PrintPortal::~PrintPortal() = default;

void PrintPortal::print(const QImage& image, const QString& title) {
    Q_UNUSED(image)
    Q_UNUSED(title)
    emit finished(Result::Failed);
}

bool PrintPortal::writePdf(const QImage& image, const QString& path, const QString& title, const QVariantMap& pageSetup) {
    Q_UNUSED(image)
    Q_UNUSED(path)
    Q_UNUSED(title)
    Q_UNUSED(pageSetup)
    return false;
}

PrintPortal::Result PrintPortal::classifyLpFailure(const QString& stderrText) {
    Q_UNUSED(stderrText)
    return Result::Failed;
}

void PrintPortal::onPrepareResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

void PrintPortal::onPrintResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

void PrintPortal::clearRequest() {}
QString PrintPortal::beginRequest(const char* slot) {
    Q_UNUSED(slot)
    return QString();
}
void PrintPortal::finish(Result result) { emit finished(result); }
void PrintPortal::printWithLp() {}
QString PrintPortal::newPdfPath() const { return QString(); }

}
