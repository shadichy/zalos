#include "update_controller.h"

#include "guarded_network_access_manager.h"
#include "zalo_client.h"
#include "fs/file_utils.h"
#include "url_policy.h"
#include "platform/app_settings.h"
#include "platform/app_updater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

#include <optional>

namespace Zalos::Core::Network {

UpdateController::UpdateController(std::function<QString(const QString&, const QString&)> tr, QObject* parent)
    : QObject(parent), m_tr(std::move(tr)) {
    if (const std::optional<Platform::PackageKind> fast = Platform::fastRuntimePackageKind()) {
        m_packageKind = *fast;
        m_packageKindReady = true;
    } else {
        const QPointer<UpdateController> guard(this);
        QThreadPool::globalInstance()->start([guard]() {
            const Platform::PackageKind kind = Platform::probeRuntimePackageKind();
            QObject* app = QCoreApplication::instance();
            if (!app) return;
            QMetaObject::invokeMethod(app, [guard, kind]() {
                if (guard) guard->applyPackageKind(kind);
            }, Qt::QueuedConnection);
        });
    }
    m_updateTimer = new QTimer(this);
    m_updateTimer->setInterval(30 * 60 * 1000);
    connect(m_updateTimer, &QTimer::timeout, this, [this]() { maybeAutoCheckUpdates(false); });
}

QString UpdateController::L(const QString& vi, const QString& en) const {
    return m_tr ? m_tr(vi, en) : vi;
}

QString UpdateController::appVersion() const {
#ifdef ZALOS_APP_VERSION
    return QStringLiteral(ZALOS_APP_VERSION);
#else
    return QCoreApplication::applicationVersion();
#endif
}

int UpdateController::compareVersions(const QString& a, const QString& b) {
    auto clean = [](const QString& s) {
        QString t = s.trimmed();
        if (t.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) t = t.mid(1);
        const int dash = t.indexOf(QLatin1Char('-'));
        if (dash >= 0) t.truncate(dash);
        return QVersionNumber::fromString(t);
    };
    return QVersionNumber::compare(clean(a), clean(b));
}

QString UpdateController::packageKind() const {
    return m_packageKindReady ? Platform::packageKindKey(m_packageKind) : QString();
}

bool UpdateController::inAppUpdateSupported() const {
bool UpdateController::inAppUpdateSupported() const {
#ifdef ZALOS_PLATFORM_ANDROID
    return false;
#else
    return m_packageKind == Platform::PackageKind::AppImage || m_packageKind == Platform::PackageKind::Deb
           || m_packageKind == Platform::PackageKind::Rpm;
#endif
}

bool UpdateController::canInAppUpdate() const {
#ifdef ZALOS_PLATFORM_ANDROID
    return false;
#else
    return m_updateAvailable
           && !m_updateAssetUrl.isEmpty()
           && (m_packageKind == Platform::PackageKind::AppImage
               || m_packageKind == Platform::PackageKind::Deb
               || m_packageKind == Platform::PackageKind::Rpm);
#endif
}

void UpdateController::applyPackageKind(Platform::PackageKind kind) {
    m_packageKind = kind;
    m_packageKindReady = true;
    const bool assetsPending = m_releaseAssetsPending;
    m_releaseAssetsPending = false;
    if (assetsPending) selectReleaseAssets();
    emit updateCheckChanged();
    if (assetsPending) handleUpdateFound();
}

void UpdateController::selectReleaseAssets() {
    if (!m_packageKindReady) return;
    const auto selected = Platform::selectAssetsForKind(m_packageKind, QSysInfo::currentCpuArchitecture(), m_releaseAssets);
    m_updateAssetName = selected.package.name;
    m_updateAssetUrl = selected.package.url;
    m_updateShaSumsUrl = selected.sha256Sums.url;
}

QString UpdateController::updateStatus() const {
    switch (m_updateState) {
    case UpdateCheckState::Checking:
        return L("Đang kiểm tra bản cập nhật...", "Checking for updates...");
    case UpdateCheckState::NetworkError:
        return L("Không kiểm tra được bản cập nhật. Zalos sẽ tự thử lại sau.",
                 "Couldn't check for updates. Zalos will try again later.");
    case UpdateCheckState::NoRelease:
        return L("Chưa có thông tin bản phát hành mới.", "No release information found.");
    case UpdateCheckState::Available:
        return L("Đã có phiên bản mới: ", "New version available: ") + m_latestVersion;
    case UpdateCheckState::UpToDate:
        return L("Bạn đang dùng phiên bản mới nhất (v", "You are on the latest version (v")
               + appVersion() + QStringLiteral(").");
    case UpdateCheckState::Downloading:
        return L("Đang tải bản cập nhật (%1%)...", "Downloading update (%1%)...")
            .arg(qRound(m_updateProgress * 100.0));
    case UpdateCheckState::Verifying:
        return L("Đang kiểm tra tệp cập nhật...", "Checking the update file...");
    case UpdateCheckState::Installing:
        return L("Đang cài đặt bản cập nhật...", "Installing update...");
    case UpdateCheckState::InstalledRestartRequired:
        return L("Đã cập nhật xong. Khởi động lại Zalos để dùng phiên bản mới.",
                 "Update installed. Restart Zalos to use the new version.");
    case UpdateCheckState::DownloadFailed:
        return L("Tải bản cập nhật thất bại. Vui lòng thử lại hoặc tải từ GitHub.",
                 "Update download failed. Please retry or download from GitHub.");
    case UpdateCheckState::VerifyFailed:
        return L("Tệp cập nhật không khớp với bản phát hành gốc. Đã hủy cập nhật để đảm bảo an toàn.",
                 "The update file doesn't match the official release. Update cancelled for safety.");
    case UpdateCheckState::InstallFailed:
        return L("Không thể tự cài đặt gói cập nhật. File đã tải tại: ",
                 "Could not install automatically. Downloaded file: ") + m_updateSavedPath;
    case UpdateCheckState::SavedToDownloads:
        return L("Không ghi được vào thư mục chứa Zalos. Đã tải bản mới về: ",
                 "Zalos's folder is read-only. Downloaded update to: ") + m_updateSavedPath;
    case UpdateCheckState::Idle:
    default:
        return QString();
    }
}

QNetworkAccessManager* UpdateController::ensureUpdateNam() {
    if (!m_updateNam) m_updateNam = new QNetworkAccessManager(this);
    return m_updateNam;
}

void UpdateController::checkForUpdates() {
    if (m_checkingUpdate || m_updatingApp) return;
    m_checkingUpdate = true;
    m_updateAvailable = false;
    m_updateInstalledRestartRequired = false;
    m_updateProgress = 0.0;
    m_latestVersion.clear();
    m_updateUrl.clear();
    m_updateAssetName.clear();
    m_updateAssetUrl.clear();
    m_updateShaSumsUrl.clear();
    m_releaseAssetsPending = false;
    m_updateSavedPath.clear();
    m_updateNotes.clear();
    m_updateState = UpdateCheckState::Checking;
    emit updateCheckChanged();

    QNetworkAccessManager* nam = ensureUpdateNam();
    QNetworkRequest req(QUrl(QStringLiteral("https://api.github.com/repos/cpfriend1721994/zalos/releases/latest")));
    req.setTransferTimeout(15000);
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("User-Agent", QByteArray("Zalos/") + appVersion().toUtf8());

    QNetworkReply* reply = nam->get(req);
    const QPointer<UpdateController> guard(this);
    connect(reply, &QNetworkReply::finished, this, [guard, reply]() {
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (!guard) return;

        guard->m_checkingUpdate = false;
        if (err != QNetworkReply::NoError) {
            guard->m_updateState = UpdateCheckState::NetworkError;
            emit guard->updateCheckChanged();
            return;
        }
        Platform::AppSettings::setValue(QStringLiteral("settings/updateLastCheck"), QDateTime::currentSecsSinceEpoch());

        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        const QString htmlUrl = obj.value(QStringLiteral("html_url")).toString().trimmed();
        if (tag.isEmpty()) {
            guard->m_updateState = UpdateCheckState::NoRelease;
            emit guard->updateCheckChanged();
            return;
        }

        guard->m_latestVersion = tag;
        guard->m_updateNotes = releaseNotesText(obj.value(QStringLiteral("body")).toString());
        guard->m_updateUrl = htmlUrl.isEmpty()
                      ? QStringLiteral("https://github.com/cpfriend1721994/zalos/releases")
                      : htmlUrl;
        if (compareVersions(tag, guard->appVersion()) > 0) {
            guard->m_updateAvailable = true;
            guard->m_updateState = UpdateCheckState::Available;
            guard->m_releaseAssets = obj.value(QStringLiteral("assets")).toArray();
            guard->m_releaseAssetsPending = !guard->m_packageKindReady;
            guard->selectReleaseAssets();
        } else {
            guard->m_updateAvailable = false;
            guard->m_updateState = UpdateCheckState::UpToDate;
        }
        emit guard->updateCheckChanged();
        guard->handleUpdateFound();
    });
}

bool UpdateController::updateCheckDue(qint64 nowSec, qint64 lastSec, int hours, bool atStartup) {
    if (hours <= 0) return false;
    if (hours == 1) return atStartup;
    return lastSec <= 0 || nowSec - lastSec >= qint64(hours) * 3600;
}

int UpdateController::updateCheckHours() const {
    return Platform::AppSettings::value(QStringLiteral("settings/updateCheckHours"), 24).toInt();
}

void UpdateController::setUpdateCheckHours(int hours) {
    if (hours != 0 && hours != 1 && hours != 24 && hours != 168) return;
    if (hours == updateCheckHours()) return;
    Platform::AppSettings::setValue(QStringLiteral("settings/updateCheckHours"), hours);
    emit settingsChanged();
    maybeAutoCheckUpdates(false);
}

bool UpdateController::autoInstallUpdates() const {
    return Platform::AppSettings::value(QStringLiteral("settings/autoInstallUpdates"), false).toBool();
}

void UpdateController::setAutoInstallUpdates(bool on) {
    if (on == autoInstallUpdates()) return;
    Platform::AppSettings::setValue(QStringLiteral("settings/autoInstallUpdates"), on);
    emit settingsChanged();
    if (on) handleUpdateFound();
}

QString UpdateController::lastUpdateCheckText() const {
    const qint64 last = Platform::AppSettings::value(QStringLiteral("settings/updateLastCheck"), 0).toLongLong();
    if (last <= 0) return QString();
    return L("Lần kiểm tra gần nhất: ", "Last checked: ")
           + QDateTime::fromSecsSinceEpoch(last).toString(QStringLiteral("HH:mm dd/MM/yyyy"));
}

void UpdateController::startUpdateSchedule() {
#ifdef ZALOS_PLATFORM_ANDROID
    return; // F-Droid handles updates; no in-app updater.
#else
    if (m_updateTimer->isActive()) return;
    m_updateTimer->start();
    QTimer::singleShot(20000, this, [this]() { maybeAutoCheckUpdates(true); });
#endif
}

void UpdateController::maybeAutoCheckUpdates(bool atStartup) {
    if (!m_updateTimer || !m_updateTimer->isActive()) return;
    const qint64 last = Platform::AppSettings::value(QStringLiteral("settings/updateLastCheck"), 0).toLongLong();
    if (updateCheckDue(QDateTime::currentSecsSinceEpoch(), last, updateCheckHours(), atStartup)) checkForUpdates();
}

void UpdateController::handleUpdateFound() {
    if (!m_updateAvailable || m_latestVersion.isEmpty() || m_updatingApp || m_updateInstalledRestartRequired) return;
    if (autoInstallUpdates() && canInAppUpdate()) {
        installAvailableUpdate();
        return;
    }
}

bool UpdateController::updateManagedByStore() {
#ifdef ZALOS_PLATFORM_ANDROID
    return true; // updates come from the F-Droid repository
#else
    return qEnvironmentVariableIsSet("SNAP") || qEnvironmentVariableIsSet("FLATPAK_ID");
#endif
}

bool UpdateController::updateFailed() const {
    return m_updateState == UpdateCheckState::DownloadFailed || m_updateState == UpdateCheckState::VerifyFailed
           || m_updateState == UpdateCheckState::InstallFailed || m_updateState == UpdateCheckState::SavedToDownloads;
}

bool UpdateController::updateBannerDue(bool available, bool busy, bool storeManaged, const QString& latest,
                                 const QString& dismissedVersion, qint64 dismissedAtSec, qint64 nowSec) {
    if (storeManaged) return false;
    if (busy) return true;
    if (!available || latest.isEmpty()) return false;
    return dismissedVersion != latest || nowSec - dismissedAtSec >= 3 * 24 * 3600;
}

bool UpdateController::updateBannerVisible() const {
    const Platform::AppSettings::Scope settings;
    return updateBannerDue(m_updateAvailable, m_updatingApp || m_updateInstalledRestartRequired, updateManagedByStore(),
                           m_latestVersion, settings.value(QStringLiteral("settings/updateDismissedVersion")).toString(),
                           settings.value(QStringLiteral("settings/updateDismissedAt"), 0).toLongLong(),
                           QDateTime::currentSecsSinceEpoch());
}

void UpdateController::dismissUpdateBanner() {
    if (m_latestVersion.isEmpty()) return;
    Platform::AppSettings::Scope settings;
    settings.setValue(QStringLiteral("settings/updateDismissedVersion"), m_latestVersion);
    settings.setValue(QStringLiteral("settings/updateDismissedAt"), QDateTime::currentSecsSinceEpoch());
    emit updateCheckChanged();
}

QString UpdateController::whatsNewFor(const QString& lastRunVersion, const QString& currentVersion) {
    if (lastRunVersion.trimmed().isEmpty() || currentVersion.trimmed().isEmpty()) return QString();
    return compareVersions(currentVersion, lastRunVersion) > 0 ? currentVersion : QString();
}

QString UpdateController::whatsNewUrl() const {
    if (m_whatsNewVersion.isEmpty()) return QString();
    QString tag = m_whatsNewVersion;
    if (!tag.startsWith(QLatin1Char('v'))) tag.prepend(QLatin1Char('v'));
    return QStringLiteral("https://github.com/cpfriend1721994/zalos/releases/tag/") + tag;
}

void UpdateController::dismissWhatsNew() {
    if (m_whatsNewVersion.isEmpty()) return;
    m_whatsNewVersion.clear();
    emit updateCheckChanged();
}

QString UpdateController::releaseNotesText(const QString& markdown) {
    static const QRegularExpression link(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)"));
    static const QRegularExpression emphasis(QStringLiteral("(\\*\\*|__|`)"));
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s*"));
    static const QRegularExpression bullet(QStringLiteral("^\\s*[-*+]\\s+"));
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QStringList lines;
    bool lastBlank = true;
    for (QString line : markdown.split(QLatin1Char('\n'))) {
        line.remove(QLatin1Char('\r'));
        line.replace(link, QStringLiteral("\\1"));
        line.remove(tag);
        line.remove(emphasis);
        line.remove(heading);
        if (line.contains(bullet)) line.replace(bullet, QStringLiteral("• "));
        line = line.trimmed();
        if (line == QLatin1String("---") || line == QLatin1String("***")) line.clear();
        if (line.isEmpty()) {
            if (!lastBlank) lines.append(QString());
            lastBlank = true;
            continue;
        }
        lines.append(line);
        lastBlank = false;
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    QString text = lines.join(QLatin1Char('\n'));
    constexpr int kMaxChars = 4000;
    if (text.size() > kMaxChars) text = text.left(kMaxChars).trimmed() + QStringLiteral("…");
    return text;
}

void UpdateController::installAvailableUpdate() {
    if (m_updatingApp || m_checkingUpdate || !canInAppUpdate()) return;

    const Platform::PackageKind kind = m_packageKind;
    const QString appImageTarget = Zalos::Core::Fs::FileUtils::trustedAppImagePath();
    if (m_updateShaSumsUrl.isEmpty()) {
        m_updateState = UpdateCheckState::VerifyFailed;
        emit updateCheckChanged();
        return;
    }
    const QString destPath = Platform::updateFilePath(
        Platform::prepareUpdateDirectory(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)),
        m_updateAssetName);
    if (destPath.isEmpty()) {
        m_updateState = UpdateCheckState::DownloadFailed;
        emit updateCheckChanged();
        return;
    }
    const auto exportUpdate = [](const QString& path) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (dir.isEmpty() || !QDir().mkpath(dir)) return path;
        const QString target = ZaloClient::uniqueFilePath(dir, QFileInfo(path).fileName());
        if (!QFile::copy(path, target)) return path;
        QFile::remove(path);
        return target;
    };

    m_updatingApp = true;
    m_updateInstalledRestartRequired = false;
    m_updateProgress = 0.0;
    m_updateSavedPath.clear();
    m_updateState = UpdateCheckState::Downloading;
    emit updateCheckChanged();

    QNetworkAccessManager* nam = ensureUpdateNam();
    auto* outFile = new QFile(destPath + QStringLiteral(".part"), this);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outFile->deleteLater();
        m_updatingApp = false;
        m_updateState = UpdateCheckState::DownloadFailed;
        emit updateCheckChanged();
        return;
    }

    QNetworkRequest req((QUrl(m_updateAssetUrl)));
    req.setTransferTimeout(120000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", QByteArray("Zalos/") + appVersion().toUtf8());

    auto writeFailed = std::make_shared<bool>(false);
    QNetworkReply* reply = nam->get(req);
    const QPointer<UpdateController> guard(this);
    connect(reply, &QNetworkReply::readyRead, this, [reply, outFile, writeFailed]() {
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && !*writeFailed && outFile->write(chunk) != chunk.size()) {
            *writeFailed = true;
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [guard](qint64 recv, qint64 total) {
        if (!guard || total <= 0) return;
        const qreal next = qBound(0.0, qreal(recv) / qreal(total), 1.0);
        if (qAbs(next - guard->m_updateProgress) >= 0.02 || next >= 1.0) {
            guard->m_updateProgress = next;
            emit guard->updateCheckChanged();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [guard, nam, reply, outFile, writeFailed, destPath, kind, appImageTarget,
                                                    exportUpdate]() {
        const QByteArray tail = reply->readAll();
        if (!tail.isEmpty() && !*writeFailed && outFile->write(tail) != tail.size()) {
            *writeFailed = true;
        }
        if (!outFile->flush()) *writeFailed = true;
        outFile->close();
        const auto err = reply->error();
        reply->deleteLater();
        if (!guard) {
            outFile->remove();
            outFile->deleteLater();
            return;
        }

        if (*writeFailed || err != QNetworkReply::NoError) {
            outFile->remove();
            outFile->deleteLater();
            guard->m_updatingApp = false;
            guard->m_updateState = UpdateCheckState::DownloadFailed;
            emit guard->updateCheckChanged();
            return;
        }

        QFile::remove(destPath);
        if (!outFile->rename(destPath)) {
            outFile->remove();
            outFile->deleteLater();
            guard->m_updatingApp = false;
            guard->m_updateState = UpdateCheckState::DownloadFailed;
            emit guard->updateCheckChanged();
            return;
        }
        outFile->deleteLater();

        auto applyPackage = [guard, destPath, kind, appImageTarget, exportUpdate]() {
            if (!guard) return;
            if (kind == Platform::PackageKind::AppImage) {
                const QFileInfo targetInfo(appImageTarget);
                if (!targetInfo.dir().exists() || !QFileInfo(targetInfo.dir().absolutePath()).isWritable()) {
                    const QString saved = exportUpdate(destPath);
                    guard->m_updatingApp = false;
                    guard->m_updateSavedPath = saved;
                    guard->m_updateState = UpdateCheckState::SavedToDownloads;
                    emit guard->updateCheckChanged();
                    Zalos::Core::Fs::FileUtils::openLocalPath(QFileInfo(saved).absolutePath());
                    return;
                }
                guard->m_updateState = UpdateCheckState::Installing;
                emit guard->updateCheckChanged();
                QThreadPool::globalInstance()->start([guard, appImageTarget, destPath, exportUpdate]() {
                    QString replaceErr;
                    const bool replaced = Platform::replaceAppImageFile(appImageTarget, destPath, &replaceErr);
                    if (replaced) QFile::remove(destPath);
                    QObject* app = QCoreApplication::instance();
                    if (!app) return;
                    QMetaObject::invokeMethod(app, [guard, replaced, destPath, exportUpdate]() {
                        if (!guard) return;
                        guard->m_updatingApp = false;
                        if (!replaced) {
                            guard->m_updateSavedPath = exportUpdate(destPath);
                            guard->m_updateState = UpdateCheckState::InstallFailed;
                        } else {
                            guard->m_updateInstalledRestartRequired = true;
                            guard->m_updateState = UpdateCheckState::InstalledRestartRequired;
                        }
                        emit guard->updateCheckChanged();
                    }, Qt::QueuedConnection);
                });
                return;
            }

            guard->m_updateState = UpdateCheckState::Installing;
            emit guard->updateCheckChanged();

            const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
            if (pkexec.isEmpty()) {
                const QString saved = exportUpdate(destPath);
                guard->m_updatingApp = false;
                guard->m_updateSavedPath = saved;
                guard->m_updateState = UpdateCheckState::InstallFailed;
                emit guard->updateCheckChanged();
                Zalos::Core::Fs::FileUtils::openLocalPath(saved);
                return;
            }

            QStringList args;
            if (kind == Platform::PackageKind::Deb) {
                args = {QStringLiteral("apt-get"), QStringLiteral("install"), QStringLiteral("-y"), destPath};
            } else {
                args = {QStringLiteral("dnf"), QStringLiteral("install"), QStringLiteral("-y"), destPath};
            }

            auto* proc = new QProcess(guard);
            connect(proc, &QProcess::finished, guard, [guard, proc, destPath, exportUpdate](int exitCode, QProcess::ExitStatus status) {
                proc->deleteLater();
                if (!guard) return;
                guard->m_updatingApp = false;
                if (status == QProcess::NormalExit && exitCode == 0) {
                    QFile::remove(destPath);
                    guard->m_updateInstalledRestartRequired = true;
                    guard->m_updateState = UpdateCheckState::InstalledRestartRequired;
                } else {
                    const QString saved = exportUpdate(destPath);
                    guard->m_updateSavedPath = saved;
                    guard->m_updateState = UpdateCheckState::InstallFailed;
                    Zalos::Core::Fs::FileUtils::openLocalPath(saved);
                }
                emit guard->updateCheckChanged();
            });
            proc->start(pkexec, args);
        };

        if (guard->m_updateShaSumsUrl.isEmpty()) {
            QFile::remove(destPath);
            guard->m_updatingApp = false;
            guard->m_updateState = UpdateCheckState::VerifyFailed;
            emit guard->updateCheckChanged();
            return;
        }

        guard->m_updateState = UpdateCheckState::Verifying;
        emit guard->updateCheckChanged();
        QNetworkRequest sumReq((QUrl(guard->m_updateShaSumsUrl)));
        sumReq.setTransferTimeout(15000);
        sumReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        sumReq.setRawHeader("User-Agent", QByteArray("Zalos/") + guard->appVersion().toUtf8());
        QNetworkReply* sumReply = nam->get(sumReq);
        connect(sumReply, &QNetworkReply::finished, guard, [guard, sumReply, destPath, applyPackage]() {
            const auto sumErr = sumReply->error();
            const QByteArray sumBody = sumReply->readAll();
            sumReply->deleteLater();
            if (!guard) return;

            const QString expected = sumErr == QNetworkReply::NoError
                ? Platform::parseSha256ForFile(sumBody, guard->m_updateAssetName)
                : QString();
            if (expected.isEmpty()) {
                QFile::remove(destPath);
                guard->m_updatingApp = false;
                guard->m_updateState = UpdateCheckState::VerifyFailed;
                emit guard->updateCheckChanged();
                return;
            }
            QThreadPool::globalInstance()->start([guard, destPath, expected, applyPackage]() {
                const bool verified = Platform::verifyFileSha256(destPath, expected);
                if (!verified) QFile::remove(destPath);
                QObject* app = QCoreApplication::instance();
                if (!app) return;
                QMetaObject::invokeMethod(app, [guard, verified, applyPackage]() {
                    if (!guard) return;
                    if (!verified) {
                        guard->m_updatingApp = false;
                        guard->m_updateState = UpdateCheckState::VerifyFailed;
                        emit guard->updateCheckChanged();
                        return;
                    }
                    applyPackage();
                }, Qt::QueuedConnection);
            });
        });
    });
}

}
