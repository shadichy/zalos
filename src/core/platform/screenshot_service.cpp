#include "platform/screenshot_service.h"

#include "fs/file_utils.h"
#include "platform/storage_manager.h"

#include <QClipboard>
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusConnection>
#endif
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusMessage>
#endif
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusObjectPath>
#endif
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusPendingCallWatcher>
#endif
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusPendingReply>
#endif
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScreen>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>

namespace Zalos::Core::Platform {

ScreenshotService::ScreenshotService(QObject* parent) : QObject(parent) {
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this]() {
        if (!m_busy) {
            m_countdownTimer.stop();
            return;
        }
        if (m_countdownSeconds > 1) {
            --m_countdownSeconds;
            emit stateChanged();
            return;
        }
        m_countdownTimer.stop();
        m_countdownSeconds = 0;
        emit stateChanged();
        executePendingCapture();
    });
}

ScreenshotService::~ScreenshotService() {
    disconnectPortal();
    if (m_activeProcess) {
        m_activeProcess->kill();
        m_activeProcess->deleteLater();
    }
    if (!m_pendingTempFile.isEmpty()) QFile::remove(m_pendingTempFile);
    cleanupPreviewTempFiles();
}

QString ScreenshotService::L(const QString& vi, const QString& en) const {
    return m_language == QLatin1String("en") ? en : vi;
}

void ScreenshotService::setLanguage(const QString& language) {
    m_language = language;
}

void ScreenshotService::registerWindow(QQuickWindow* window) {
    m_window = window;
}

void ScreenshotService::registerChatItem(QQuickItem* item) {
    m_chatItem = item;
}

QString ScreenshotService::aspectRatioLabel() const {
    const int w = m_renderedImage.width();
    const int h = m_renderedImage.height();
    if (w <= 0 || h <= 0) return {};
    const int g = std::gcd(w, h);
    const int rw = w / g;
    const int rh = h / g;
    if (rw <= 32 && rh <= 32) return QStringLiteral("%1:%2").arg(rw).arg(rh);
    return {};
}

void ScreenshotService::setStyledFrame(bool enabled) {
    if (m_styledFrame == enabled) return;
    m_styledFrame = enabled;
    if (m_previewOpen && !m_baseImage.isNull()) renderPreview();
    else emit previewChanged();
}

void ScreenshotService::setDarkBackdrop(bool dark) {
    if (m_darkBackdrop == dark) return;
    m_darkBackdrop = dark;
    if (m_previewOpen && m_styledFrame && !m_baseImage.isNull()) renderPreview();
    else emit previewChanged();
}

int ScreenshotService::mosaicCount() const {
    int count = 0;
    for (const EditOp& op : m_edits) {
        if (op.type == EditOp::Type::Mosaic) ++count;
    }
    return count;
}

bool ScreenshotService::hasCrop() const {
    for (const EditOp& op : m_edits) {
        if (op.type == EditOp::Type::Crop) return true;
    }
    return false;
}

void ScreenshotService::captureZalosWindow(int delaySeconds) {
    if (m_busy) return;
    startCountdown(PendingTarget::Window, false, delaySeconds);
}

void ScreenshotService::captureZalosWindowRegion() {
    if (m_busy) return;
    startCountdown(PendingTarget::WindowRegion, false, 0);
}

void ScreenshotService::captureChatArea(int delaySeconds) {
    if (m_busy) return;
    startCountdown(PendingTarget::ChatArea, false, delaySeconds);
}

void ScreenshotService::captureRegion(bool hideWindow, int delaySeconds) {
    if (m_busy) return;
    startCountdown(PendingTarget::Region, hideWindow, delaySeconds);
}

void ScreenshotService::startCountdown(PendingTarget target, bool hideWindow, int delaySeconds) {
    ++m_captureToken;
    m_busy = true;
    m_pendingTarget = target;
    m_pendingHideWindow = hideWindow;
    m_windowHiddenForCapture = false;
    m_countdownSeconds = std::max(0, delaySeconds);
    emit stateChanged();

    if (m_countdownSeconds > 0) {
        m_countdownTimer.start();
        return;
    }
    executePendingCapture();
}

void ScreenshotService::executePendingCapture() {
    const quint64 token = m_captureToken;
    switch (m_pendingTarget) {
    case PendingTarget::Window:
        QTimer::singleShot(60, this, [this, token]() {
            if (!m_busy || token != m_captureToken) return;
            executeWindowCapture(QStringLiteral("window"));
        });
        break;
    case PendingTarget::WindowRegion:
        QTimer::singleShot(60, this, [this, token]() {
            if (!m_busy || token != m_captureToken) return;
            executeWindowCapture(QStringLiteral("window_region"));
        });
        break;
    case PendingTarget::ChatArea:
        QTimer::singleShot(60, this, [this, token]() {
            if (!m_busy || token != m_captureToken) return;
            executeChatAreaCapture();
        });
        break;
    case PendingTarget::Region:
        if (m_pendingHideWindow) {
            m_windowHiddenForCapture = true;
            emit hideWindowRequested();
            QTimer::singleShot(400, this, [this, token]() {
                if (!m_busy || token != m_captureToken) return;
                executeRegionCapture();
            });
        } else {
            QTimer::singleShot(60, this, [this, token]() {
                if (!m_busy || token != m_captureToken) return;
                executeRegionCapture();
            });
        }
        break;
    case PendingTarget::None:
        finishCaptureFailed();
        break;
    }
}

void ScreenshotService::executeWindowCapture(const QString& mode) {
    if (!m_window) {
        finishCaptureFailed(L(QStringLiteral("Không thể chụp cửa sổ ứng dụng"), QStringLiteral("Unable to capture application window")));
        return;
    }
    const QImage img = m_window->grabWindow();
    if (img.isNull() || img.width() <= 4 || img.height() <= 4) {
        finishCaptureFailed(L(QStringLiteral("Không thể chụp cửa sổ ứng dụng"), QStringLiteral("Unable to capture application window")));
        return;
    }
    finishCaptureWithImage(img, mode);
}

void ScreenshotService::executeChatAreaCapture() {
    if (!m_window) {
        finishCaptureFailed(L(QStringLiteral("Không thể chụp khung trò chuyện"), QStringLiteral("Unable to capture chat area")));
        return;
    }
    QImage img = m_window->grabWindow();
    if (img.isNull() || img.width() <= 4 || img.height() <= 4) {
        finishCaptureFailed(L(QStringLiteral("Không thể chụp khung trò chuyện"), QStringLiteral("Unable to capture chat area")));
        return;
    }
    if (m_chatItem && m_chatItem->isVisible() && m_chatItem->width() > 4 && m_chatItem->height() > 4) {
        const qreal dpr = img.devicePixelRatio() > 0.0 ? img.devicePixelRatio() : 1.0;
        const QRectF sceneRect = m_chatItem->mapRectToScene(QRectF(0, 0, m_chatItem->width(), m_chatItem->height()));
        const QRect cropRect = QRect(
            static_cast<int>(std::round(sceneRect.x() * dpr)),
            static_cast<int>(std::round(sceneRect.y() * dpr)),
            static_cast<int>(std::round(sceneRect.width() * dpr)),
            static_cast<int>(std::round(sceneRect.height() * dpr))
        ).intersected(img.rect());
        if (cropRect.width() > 4 && cropRect.height() > 4) {
            img = img.copy(cropRect);
        }
    }
    finishCaptureWithImage(img, QStringLiteral("chat"));
}

void ScreenshotService::executeRegionCapture() {
    const quint64 token = m_captureToken;
    const QString tempPath = StorageManager::privateTempDir()
        + QStringLiteral("/zalos_shot_%1.png").arg(QDateTime::currentMSecsSinceEpoch());
    m_pendingTempFile = tempPath;

    auto runFileCapture = [this, token, tempPath](const QString& program, const QStringList& args, bool readStdout) {
        auto* proc = new QProcess(this);
        m_activeProcess = proc;
        proc->setProcessEnvironment(Fs::FileUtils::launchEnvironment(QProcessEnvironment::systemEnvironment()));
        auto settled = std::make_shared<bool>(false);
        connect(proc, &QProcess::errorOccurred, this, [this, proc, token, tempPath, settled](QProcess::ProcessError) {
            if (*settled) return;
            *settled = true;
            if (m_activeProcess == proc) m_activeProcess.clear();
            proc->deleteLater();
            QFile::remove(tempPath);
            if (m_pendingTempFile == tempPath) m_pendingTempFile.clear();
            if (!m_busy || token != m_captureToken) return;
            finishCaptureFailed(L(QStringLiteral("Không thể khởi chạy công cụ chụp màn hình"), QStringLiteral("Couldn't start screenshot tool")));
        });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, proc, token, tempPath, readStdout, settled](int exitCode, QProcess::ExitStatus status) {
            if (*settled) return;
            *settled = true;
            const QByteArray stdoutData = readStdout ? proc->readAllStandardOutput() : QByteArray();
            if (m_activeProcess == proc) m_activeProcess.clear();
            proc->deleteLater();

            QImage img;
            if (status == QProcess::NormalExit && exitCode == 0) {
                if (readStdout) {
                    img = QImage::fromData(stdoutData, "PNG");
                } else if (QFile::exists(tempPath) && QFileInfo(tempPath).size() > 0) {
                    img = QImage(tempPath);
                }
            }
            QFile::remove(tempPath);
            if (m_pendingTempFile == tempPath) m_pendingTempFile.clear();

            if (!m_busy || token != m_captureToken) return;
            if (status != QProcess::NormalExit || exitCode != 0) {
                finishCaptureFailed();
                return;
            }
            if (img.isNull() || img.width() <= 4 || img.height() <= 4) {
                finishCaptureFailed(L(QStringLiteral("Ảnh chụp màn hình không hợp lệ"), QStringLiteral("Captured screenshot is invalid")));
                return;
            }
            finishCaptureWithImage(img, QStringLiteral("region"));
        });
        proc->start(program, args);
    };

    const QString spectacle = QStandardPaths::findExecutable(QStringLiteral("spectacle"));
    if (!spectacle.isEmpty()) {
        runFileCapture(spectacle, {QStringLiteral("-r"), QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("-o"), tempPath}, false);
        return;
    }

    const QString gnomeShot = QStandardPaths::findExecutable(QStringLiteral("gnome-screenshot"));
    if (!gnomeShot.isEmpty()) {
        runFileCapture(gnomeShot, {QStringLiteral("-a"), QStringLiteral("-f"), tempPath}, false);
        return;
    }

    const QString flameshot = QStandardPaths::findExecutable(QStringLiteral("flameshot"));
    if (!flameshot.isEmpty()) {
        m_pendingTempFile.clear();
        runFileCapture(flameshot, {QStringLiteral("gui"), QStringLiteral("--raw")}, true);
        return;
    }

    const QString grim = QStandardPaths::findExecutable(QStringLiteral("grim"));
    const QString slurp = QStandardPaths::findExecutable(QStringLiteral("slurp"));
    if (!grim.isEmpty() && !slurp.isEmpty()) {
        runFileCapture(QStringLiteral("sh"),
                       {QStringLiteral("-c"), QStringLiteral("geom=$(\"$1\") || exit 1; exec \"$2\" -g \"$geom\" \"$3\""),
                        QStringLiteral("sh"), slurp, grim, tempPath},
                       false);
        return;
    }

    const QString maim = QStandardPaths::findExecutable(QStringLiteral("maim"));
    if (!maim.isEmpty()) {
        runFileCapture(maim, {QStringLiteral("-s"), tempPath}, false);
        return;
    }

    m_pendingTempFile.clear();
    captureViaPortal();
}

#ifndef ZALOS_PLATFORM_ANDROID
void ScreenshotService::captureViaPortal() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        if (!tryScreenGrabFallback(L(QStringLiteral("Đã chụp toàn màn hình"), QStringLiteral("Captured full screen")))) {
            finishCaptureFailed(L(QStringLiteral("Không tìm thấy công cụ chụp màn hình (cài đặt spectacle, gnome-screenshot hoặc flameshot)"),
                                  QStringLiteral("No screenshot utility found (please install spectacle, gnome-screenshot, or flameshot)")));
        }
        return;
    }

    disconnectPortal();
    const QString token = QStringLiteral("zalos_shot_%1").arg(QDateTime::currentMSecsSinceEpoch());
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    m_portalRequestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), m_portalRequestPath,
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onPortalResponse(uint,QVariantMap)));

    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                      QStringLiteral("/org/freedesktop/portal/desktop"),
                                                      QStringLiteral("org.freedesktop.portal.Screenshot"),
                                                      QStringLiteral("Screenshot"));
    QVariantMap options{{QStringLiteral("interactive"), true}, {QStringLiteral("modal"), true}, {QStringLiteral("handle_token"), token}};
    msg << QString() << options;

    const quint64 captureToken = m_captureToken;
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, captureToken](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (!m_busy || captureToken != m_captureToken) return;
        if (!w->isError()) {
            QDBusPendingReply<QDBusObjectPath> reply = *w;
            if (reply.isValid() && !reply.value().path().isEmpty()) {
                const QString actualPath = reply.value().path();
                if (actualPath != m_portalRequestPath) {
                    QDBusConnection bus = QDBusConnection::sessionBus();
                    bus.disconnect(QStringLiteral("org.freedesktop.portal.Desktop"), m_portalRequestPath,
                                   QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                   this, SLOT(onPortalResponse(uint,QVariantMap)));
                    m_portalRequestPath = actualPath;
                    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), m_portalRequestPath,
                                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                this, SLOT(onPortalResponse(uint,QVariantMap)));
                }
            }
            return;
        }

        disconnectPortal();
        if (!tryScreenGrabFallback(L(QStringLiteral("Đã chụp toàn màn hình"), QStringLiteral("Captured full screen")))) {
            finishCaptureFailed(L(QStringLiteral("Không mở được công cụ chụp màn hình (hãy cài đặt spectacle, gnome-screenshot hoặc xdg-desktop-portal)"),
                                  QStringLiteral("Couldn't open screenshot tool (needs spectacle, gnome-screenshot, or xdg-desktop-portal)")));
        }
    });
}
#else
void ScreenshotService::captureViaPortal() {
    finishCaptureFailed(L(QStringLiteral("Chụp màn hình không khả dụng trên nền tảng này"), QStringLiteral("Screen capture is not available on this platform")));
}
#endif

#ifndef ZALOS_PLATFORM_ANDROID
    disconnectPortal();
    if (!m_busy) return;
    if (response == 1) {
        finishCaptureFailed();
        return;
    }
    if (response != 0) {
        if (!tryScreenGrabFallback(L(QStringLiteral("Đã chụp toàn màn hình"), QStringLiteral("Captured full screen")))) {
            finishCaptureFailed(L(QStringLiteral("Không thể chụp màn hình"), QStringLiteral("Unable to capture screenshot")));
        }
        return;
    }
    const QString uri = results.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty()) {
        finishCaptureFailed(L(QStringLiteral("Không nhận được ảnh chụp màn hình"), QStringLiteral("No screenshot image returned")));
        return;
    }
    const QUrl url(uri);
    const QString localPath = url.isLocalFile() ? url.toLocalFile() : uri;
    const QImage img(localPath);
    if (img.isNull() || img.width() <= 4 || img.height() <= 4) {
        finishCaptureFailed(L(QStringLiteral("Ảnh chụp màn hình không hợp lệ"), QStringLiteral("Captured screenshot is invalid")));
        return;
    }
    finishCaptureWithImage(img, QStringLiteral("region"));
}
#else
void ScreenshotService::onPortalResponse(uint, const QVariantMap&) {}
#endif

bool ScreenshotService::tryScreenGrabFallback(const QString& noticeText) {
    if (!QGuiApplication::platformName().contains(QLatin1String("xcb"))) return false;
    QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen) return false;
    const QPixmap pix = screen->grabWindow(0);
    if (pix.isNull() || pix.width() <= 4 || pix.height() <= 4) return false;
    const QImage img = pix.toImage();
    if (img.isNull() || img.width() <= 4 || img.height() <= 4) return false;
    finishCaptureWithImage(img, QStringLiteral("region"));
    if (!noticeText.isEmpty()) emit noticeRequested(noticeText);
    return true;
}

void ScreenshotService::finishCaptureWithImage(const QImage& img, const QString& mode) {
    const bool shouldRestore = m_windowHiddenForCapture;
    m_busy = false;
    m_countdownSeconds = 0;
    m_pendingTarget = PendingTarget::None;
    m_pendingHideWindow = false;
    m_windowHiddenForCapture = false;
    emit stateChanged();
    if (shouldRestore) emit restoreWindowRequested();

    m_captureMode = mode;
    m_baseImage = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_edits.clear();
    m_previewOpen = true;
    renderPreview();
}

void ScreenshotService::finishCaptureFailed(const QString& noticeText) {
    const bool shouldRestore = m_windowHiddenForCapture;
    m_busy = false;
    m_countdownSeconds = 0;
    m_pendingTarget = PendingTarget::None;
    m_pendingHideWindow = false;
    m_windowHiddenForCapture = false;
    emit stateChanged();
    if (shouldRestore) emit restoreWindowRequested();
    if (!noticeText.isEmpty()) emit noticeRequested(noticeText);
}

void ScreenshotService::cancelCapture() {
    ++m_captureToken;
    m_countdownTimer.stop();
    disconnectPortal();
    if (m_activeProcess) {
        m_activeProcess->kill();
        m_activeProcess->deleteLater();
        m_activeProcess.clear();
    }
    if (!m_pendingTempFile.isEmpty()) {
        QFile::remove(m_pendingTempFile);
        m_pendingTempFile.clear();
    }
    const bool shouldRestore = m_windowHiddenForCapture;
    const bool wasBusy = m_busy || m_countdownSeconds > 0;
    m_busy = false;
    m_countdownSeconds = 0;
    m_pendingTarget = PendingTarget::None;
    m_pendingHideWindow = false;
    m_windowHiddenForCapture = false;
    if (wasBusy) emit stateChanged();
    if (shouldRestore) emit restoreWindowRequested();
}

#ifndef ZALOS_PLATFORM_ANDROID
    if (m_portalRequestPath.isEmpty()) return;
    QDBusConnection::sessionBus().disconnect(QStringLiteral("org.freedesktop.portal.Desktop"), m_portalRequestPath,
                                             QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                             this, SLOT(onPortalResponse(uint,QVariantMap)));
    m_portalRequestPath.clear();
}
#else
void ScreenshotService::disconnectPortal() { m_portalRequestPath.clear(); }
#endif

QRectF ScreenshotService::mapFromRenderedToContent(qreal nx, qreal ny, qreal nw, qreal nh) const {
    const qreal cw = m_contentNormRect.width() > 0.0 ? m_contentNormRect.width() : 1.0;
    const qreal ch = m_contentNormRect.height() > 0.0 ? m_contentNormRect.height() : 1.0;
    const qreal x1 = std::clamp((nx - m_contentNormRect.x()) / cw, 0.0, 1.0);
    const qreal y1 = std::clamp((ny - m_contentNormRect.y()) / ch, 0.0, 1.0);
    const qreal x2 = std::clamp((nx + nw - m_contentNormRect.x()) / cw, x1, 1.0);
    const qreal y2 = std::clamp((ny + nh - m_contentNormRect.y()) / ch, y1, 1.0);
    return QRectF(x1, y1, x2 - x1, y2 - y1);
}

void ScreenshotService::addMosaicRect(qreal nx, qreal ny, qreal nw, qreal nh) {
    if (!m_previewOpen || m_baseImage.isNull()) return;
    const QRectF mapped = mapFromRenderedToContent(nx, ny, nw, nh);
    if (mapped.width() < 0.005 || mapped.height() < 0.005) return;
    m_edits.append(EditOp{EditOp::Type::Mosaic, mapped});
    renderPreview();
}

void ScreenshotService::applyCrop(qreal nx, qreal ny, qreal nw, qreal nh) {
    if (!m_previewOpen || m_baseImage.isNull()) return;
    const QRectF mapped = mapFromRenderedToContent(nx, ny, nw, nh);
    if (mapped.width() < 0.02 || mapped.height() < 0.02) return;
    const QImage current = buildEditedImage();
    const QRect r = normalizedToPixelRect(mapped, current.size());
    if (r.width() < 8 || r.height() < 8) return;
    m_edits.append(EditOp{EditOp::Type::Crop, mapped});
    renderPreview();
}

void ScreenshotService::undoEdit() {
    if (m_edits.isEmpty()) return;
    m_edits.removeLast();
    renderPreview();
}

void ScreenshotService::resetEdits() {
    if (m_edits.isEmpty() && !m_styledFrame) return;
    m_edits.clear();
    m_styledFrame = false;
    renderPreview();
}

bool ScreenshotService::copyToClipboard() {
    if (m_renderedImage.isNull()) return false;
    QGuiApplication::clipboard()->setImage(m_renderedImage);
    emit noticeRequested(L(QStringLiteral("Đã sao chép ảnh chụp vào bảng nhớ tạm"),
                           QStringLiteral("Screenshot copied to clipboard")));
    return true;
}

void ScreenshotService::sendToChat() {
    if (m_renderedImage.isNull()) return;
    const QString path = writeTempPng(m_renderedImage, QStringLiteral("zalos_shot_send"));
    if (path.isEmpty()) {
        emit noticeRequested(L(QStringLiteral("Không thể lưu ảnh chụp để gửi"), QStringLiteral("Unable to save screenshot for sending")));
        return;
    }
    emit sendFileRequested(path);
    closePreview();
}

void ScreenshotService::addToDraft() {
    if (m_renderedImage.isNull()) return;
    const QString path = writeTempPng(m_renderedImage, QStringLiteral("zalos_shot_draft"));
    if (path.isEmpty()) {
        emit noticeRequested(L(QStringLiteral("Không thể lưu ảnh chụp vào ô soạn thảo"), QStringLiteral("Unable to save screenshot to composer")));
        return;
    }
    emit addToDraftRequested(path);
    closePreview();
}

bool ScreenshotService::saveToUrl(const QUrl& destinationFileUrl) {
    return saveToFile(destinationFileUrl.isLocalFile() ? destinationFileUrl.toLocalFile() : destinationFileUrl.toString());
}

bool ScreenshotService::saveToFile(const QString& destinationFileUrl) {
    if (m_renderedImage.isNull()) return false;
    const QUrl url(destinationFileUrl);
    QString dest = url.isLocalFile() ? url.toLocalFile() : destinationFileUrl;
    dest = dest.trimmed();
    if (dest.isEmpty()) {
        emit noticeRequested(L(QStringLiteral("Không lưu được ảnh chụp màn hình"), QStringLiteral("Couldn't save the screenshot")));
        return false;
    }
    const QString ext = QFileInfo(dest).suffix().toLower();
    if (ext != QLatin1String("png") && ext != QLatin1String("jpg")
        && ext != QLatin1String("jpeg") && ext != QLatin1String("webp")) {
        dest += QStringLiteral(".png");
    }
    QDir().mkpath(QFileInfo(dest).absolutePath());
    if (!m_renderedImage.save(dest)) {
        emit noticeRequested(L(QStringLiteral("Không lưu được ảnh chụp màn hình"), QStringLiteral("Couldn't save the screenshot")));
        return false;
    }
    QFile::setPermissions(dest, QFile::ReadOwner | QFile::WriteOwner);
    emit noticeRequested(L(QStringLiteral("Đã lưu ảnh chụp vào "), QStringLiteral("Saved screenshot to ")) + dest);
    return true;
}

QString ScreenshotService::prepareSaveFile() {
    if (m_renderedImage.isNull()) return {};
    const QString path = writeTempPng(m_renderedImage, QStringLiteral("zalos_shot_save"));
    if (!path.isEmpty()) m_previewTempFiles.append(path);
    return path;
}

void ScreenshotService::closePreview() {
    const bool wasOpen = m_previewOpen;
    m_previewOpen = false;
    m_styledFrame = false;
    m_previewUrl.clear();
    m_previewPath.clear();
    m_baseImage = QImage();
    m_renderedImage = QImage();
    m_contentNormRect = QRectF(0.0, 0.0, 1.0, 1.0);
    m_edits.clear();
    cleanupPreviewTempFiles();
    if (wasOpen) emit previewChanged();
}

void ScreenshotService::captureFromImageForTesting(const QImage& img, const QString& mode) {
    if (img.isNull() || img.width() <= 4 || img.height() <= 4) return;
    m_busy = false;
    m_countdownSeconds = 0;
    m_captureMode = mode.isEmpty() ? QStringLiteral("window") : mode;
    m_baseImage = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_edits.clear();
    m_previewOpen = true;
    renderPreview();
}

void ScreenshotService::cleanupPreviewTempFiles() {
    for (const QString& path : std::as_const(m_previewTempFiles)) {
        if (!path.isEmpty()) QFile::remove(path);
    }
    m_previewTempFiles.clear();
}

void ScreenshotService::renderPreview() {
    if (m_baseImage.isNull()) {
        m_renderedImage = QImage();
        m_previewPath.clear();
        m_previewUrl.clear();
        emit previewChanged();
        return;
    }
    QImage edited = buildEditedImage();
    if (m_styledFrame && !edited.isNull()) {
        const int pad = std::max(24, std::min(edited.width(), edited.height()) / 16);
        const int outW = edited.width() + pad * 2;
        const int outH = edited.height() + pad * 2;
        m_contentNormRect = QRectF(qreal(pad) / outW, qreal(pad) / outH,
                                   qreal(edited.width()) / outW, qreal(edited.height()) / outH);
        m_renderedImage = applyStyledFrame(edited);
    } else {
        m_contentNormRect = QRectF(0.0, 0.0, 1.0, 1.0);
        m_renderedImage = edited;
    }
    const QString path = writeTempPng(m_renderedImage, QStringLiteral("zalos_shot_preview_%1").arg(++m_previewSeq));
    cleanupPreviewTempFiles();
    if (!path.isEmpty()) {
        m_previewTempFiles.append(path);
        m_previewPath = path;
        m_previewUrl = QUrl::fromLocalFile(path).toString();
    } else {
        m_previewPath.clear();
        m_previewUrl.clear();
    }
    emit previewChanged();
}

QImage ScreenshotService::buildEditedImage() const {
    QImage work = m_baseImage;
    for (const EditOp& op : m_edits) {
        const QRect r = normalizedToPixelRect(op.rect, work.size());
        if (op.type == EditOp::Type::Crop) {
            if (r.width() >= 4 && r.height() >= 4) work = work.copy(r);
        } else if (op.type == EditOp::Type::Mosaic) {
            pixelateRegion(work, r);
        }
    }
    return work;
}

QImage ScreenshotService::applyStyledFrame(const QImage& source) const {
    if (source.isNull()) return source;
    const int w = source.width();
    const int h = source.height();
    const int pad = std::max(24, std::min(w, h) / 16);
    const int outW = w + pad * 2;
    const int outH = h + pad * 2;

    QImage canvas(outW, outH, QImage::Format_ARGB32_Premultiplied);
    canvas.setDevicePixelRatio(source.devicePixelRatio());
    canvas.fill(Qt::transparent);

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QLinearGradient grad(0, 0, outW, outH);
    if (m_darkBackdrop) {
        grad.setColorAt(0.0, QColor(28, 36, 54));
        grad.setColorAt(1.0, QColor(15, 20, 32));
    } else {
        grad.setColorAt(0.0, QColor(232, 240, 254));
        grad.setColorAt(1.0, QColor(214, 228, 248));
    }
    p.fillRect(QRect(0, 0, outW, outH), grad);

    const qreal radius = 12.0;
    const int shadowSteps = 8;
    for (int i = shadowSteps; i >= 1; --i) {
        const qreal expand = i * 2.0;
        const int alpha = m_darkBackdrop ? (18 - i) : (12 - i);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, std::max(2, alpha)));
        p.drawRoundedRect(QRectF(pad - expand * 0.5, pad - expand * 0.25 + 4.0, w + expand, h + expand),
                          radius + expand * 0.3, radius + expand * 0.3);
    }

    QPainterPath clipPath;
    clipPath.addRoundedRect(QRectF(pad, pad, w, h), radius, radius);
    p.save();
    p.setClipPath(clipPath);
    p.drawImage(QPoint(pad, pad), source);
    p.restore();

    p.setPen(QPen(m_darkBackdrop ? QColor(255, 255, 255, 38) : QColor(0, 0, 0, 28), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(pad + 0.5, pad + 0.5, w - 1.0, h - 1.0), radius, radius);
    p.end();
    return canvas;
}

QString ScreenshotService::writeTempPng(const QImage& img, const QString& prefix) const {
    if (img.isNull()) return {};
    const QString dir = StorageManager::privateTempDir();
    QDir().mkpath(dir);
    const QString path = QStringLiteral("%1/%2_%3.png").arg(dir, prefix).arg(QDateTime::currentMSecsSinceEpoch());
    if (!img.save(path, "PNG")) return {};
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    return path;
}

QRect ScreenshotService::normalizedToPixelRect(const QRectF& norm, const QSize& size) {
    if (size.isEmpty()) return {};
    const int x = std::clamp(static_cast<int>(std::round(norm.x() * size.width())), 0, size.width() - 1);
    const int y = std::clamp(static_cast<int>(std::round(norm.y() * size.height())), 0, size.height() - 1);
    const int right = std::clamp(static_cast<int>(std::round((norm.x() + norm.width()) * size.width())), x + 1, size.width());
    const int bottom = std::clamp(static_cast<int>(std::round((norm.y() + norm.height()) * size.height())), y + 1, size.height());
    return QRect(x, y, right - x, bottom - y);
}

void ScreenshotService::pixelateRegion(QImage& img, const QRect& rect) {
    const QRect r = rect.intersected(img.rect());
    if (r.width() < 2 || r.height() < 2) return;
    const int block = std::clamp(std::min(r.width(), r.height()) / 10, 8, 24);
    const QImage region = img.copy(r);
    const QImage small = region.scaled(std::max(1, r.width() / block),
                                       std::max(1, r.height() / block),
                                       Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation);
    const QImage pixelated = small.scaled(r.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
    QPainter p(&img);
    p.drawImage(r.topLeft(), pixelated);
}

}
