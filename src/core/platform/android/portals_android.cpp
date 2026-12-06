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

namespace Zalos::Core::Call {

PortalScreenCast::PortalScreenCast(QObject* parent) : QObject(parent) {}
PortalScreenCast::~PortalScreenCast() = default;

bool PortalScreenCast::pipeWireAvailable() { return false; }
bool PortalScreenCast::available() { return false; }
bool PortalScreenCast::start() { return false; }
void PortalScreenCast::stop() {}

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
