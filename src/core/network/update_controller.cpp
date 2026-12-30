#include "update_controller.h"

#include "guarded_network_access_manager.h"
#include "fs/file_utils.h"
#include "base/url_policy.h"
#include "base/app_settings.h"
#include "platform/app_updater.h"
#include "base/text_fold.h"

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

namespace {

QNetworkReply* getUpdateReply(QNetworkAccessManager* nam, QNetworkRequest req) {
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    QNetworkReply* reply = nam->get(req);
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
        if (Platform::isAllowedUpdateUrl(target)) {
            reply->redirectAllowed();
        } else {
            reply->abort();
        }
    });
    return reply;
}

QString moveToDownloads(const QString& path) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) return path;
    const QString target = Zalos::Core::Fs::FileUtils::uniqueFilePath(dir, QFileInfo(path).fileName());
    if (!QFile::copy(path, target)) return path;
    QFile::remove(path);
    return target;
}

}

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
    if (!m_updateNam) m_updateNam = new SafeNetworkAccessManager(this);
    return m_updateNam;
}

void UpdateController::useNetworkForTesting(QNetworkAccessManager* network, Platform::PackageKind kind) {
    m_updateNam = network;
    applyPackageKind(kind);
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

    QNetworkReply* reply = getUpdateReply(nam, req);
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
        AppSettings::setValue(QStringLiteral("settings/updateLastCheck"), QDateTime::currentSecsSinceEpoch());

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
    return AppSettings::value(QStringLiteral("settings/updateCheckHours"), 24).toInt();
}

void UpdateController::setUpdateCheckHours(int hours) {
    if (hours != 0 && hours != 1 && hours != 24 && hours != 168) return;
    if (hours == updateCheckHours()) return;
    AppSettings::setValue(QStringLiteral("settings/updateCheckHours"), hours);
    emit settingsChanged();
    maybeAutoCheckUpdates(false);
}

bool UpdateController::autoInstallUpdates() const {
    return AppSettings::value(QStringLiteral("settings/autoInstallUpdates"), false).toBool();
}

void UpdateController::setAutoInstallUpdates(bool on) {
    if (on == autoInstallUpdates()) return;
    AppSettings::setValue(QStringLiteral("settings/autoInstallUpdates"), on);
    emit settingsChanged();
    if (on) handleUpdateFound();
}

QString UpdateController::lastUpdateCheckText() const {
    const qint64 last = AppSettings::value(QStringLiteral("settings/updateLastCheck"), 0).toLongLong();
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
    const qint64 last = AppSettings::value(QStringLiteral("settings/updateLastCheck"), 0).toLongLong();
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
    const AppSettings::Scope settings;
    return updateBannerDue(m_updateAvailable, m_updatingApp || m_updateInstalledRestartRequired, updateManagedByStore(),
                           m_latestVersion, settings.value(QStringLiteral("settings/updateDismissedVersion")).toString(),
                           settings.value(QStringLiteral("settings/updateDismissedAt"), 0).toLongLong(),
                           QDateTime::currentSecsSinceEpoch());
}

void UpdateController::dismissUpdateBanner() {
    if (m_latestVersion.isEmpty()) return;
    AppSettings::Scope settings;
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
    if (text.size() > kMaxChars) text = leftWhole(text, kMaxChars).trimmed() + QStringLiteral("…");
    return text;
}

void UpdateController::setUpdateState(UpdateCheckState state) {
    m_updateState = state;
    emit updateCheckChanged();
}

void UpdateController::finishUpdate(UpdateCheckState state) {
    m_updatingApp = false;
    setUpdateState(state);
}

void UpdateController::keepUpdateFile(const UpdateJob& job, UpdateCheckState state) {
    m_updateSavedPath = moveToDownloads(job.file);
    finishUpdate(state);
}

QNetworkReply* UpdateController::getUpdateFile(const QString& url, int timeoutMs) {
    QNetworkRequest req((QUrl(url)));
    req.setTransferTimeout(timeoutMs);
    req.setRawHeader("User-Agent", QByteArray("Zalos/") + appVersion().toUtf8());
    return getUpdateReply(ensureUpdateNam(), req);
}

void UpdateController::installAvailableUpdate() {
    if (m_updatingApp || m_checkingUpdate || !canInAppUpdate()) return;

    if (m_updateShaSumsUrl.isEmpty() || !Platform::isAllowedUpdateUrl(QUrl(m_updateShaSumsUrl))) {
        finishUpdate(UpdateCheckState::VerifyFailed);
        return;
    }
    UpdateJob job;
    job.kind = m_packageKind;
    job.appImage = Zalos::Core::Fs::FileUtils::trustedAppImagePath();
    job.file = Platform::updateFilePath(
        Platform::prepareUpdateDirectory(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)),
        m_updateAssetName);
    if (job.file.isEmpty() || !Platform::isAllowedUpdateUrl(QUrl(m_updateAssetUrl))) {
        finishUpdate(UpdateCheckState::DownloadFailed);
        return;
    }

    m_updatingApp = true;
    m_updateInstalledRestartRequired = false;
    m_updateProgress = 0.0;
    m_updateSavedPath.clear();
    setUpdateState(UpdateCheckState::Downloading);
    downloadUpdate(job);
}

void UpdateController::downloadUpdate(const UpdateJob& job) {
    const auto part = std::make_shared<QFile>(job.file + QStringLiteral(".part"));
    if (!part->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        finishUpdate(UpdateCheckState::DownloadFailed);
        return;
    }

    const auto writeFailed = std::make_shared<bool>(false);
    QNetworkReply* reply = getUpdateFile(m_updateAssetUrl, 120000);
    const auto store = [reply, part, writeFailed]() {
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && !*writeFailed && part->write(chunk) != chunk.size()) *writeFailed = true;
    };
    connect(reply, &QNetworkReply::readyRead, this, [reply, store, writeFailed]() {
        store();
        if (*writeFailed) reply->abort();
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 recv, qint64 total) {
        if (total <= 0) return;
        const qreal next = qBound(0.0, qreal(recv) / qreal(total), 1.0);
        if (qAbs(next - m_updateProgress) >= 0.02 || next >= 1.0) {
            m_updateProgress = next;
            emit updateCheckChanged();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, part, store, writeFailed, job]() {
        store();
        const bool written = part->flush() && !*writeFailed;
        part->close();
        const bool received = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        if (written && received) {
            QFile::remove(job.file);
            if (part->rename(job.file)) {
                fetchUpdateChecksum(job);
                return;
            }
        }
        part->remove();
        finishUpdate(UpdateCheckState::DownloadFailed);
    });
}

void UpdateController::fetchUpdateChecksum(const UpdateJob& job) {
    setUpdateState(UpdateCheckState::Verifying);
    QNetworkReply* reply = getUpdateFile(m_updateShaSumsUrl, 15000);
    connect(reply, &QNetworkReply::finished, this, [this, reply, job]() {
        reply->deleteLater();
        UpdateJob checked = job;
        if (reply->error() == QNetworkReply::NoError)
            checked.sha256 = Platform::parseSha256ForFile(reply->readAll(), m_updateAssetName);
        if (checked.sha256.isEmpty()) {
            QFile::remove(job.file);
            finishUpdate(UpdateCheckState::VerifyFailed);
            return;
        }
        verifyUpdate(checked);
    });
}

void UpdateController::verifyUpdate(const UpdateJob& job) {
    const QPointer<UpdateController> guard(this);
    QThreadPool::globalInstance()->start([guard, job]() {
        const bool verified = Platform::verifyFileSha256(job.file, job.sha256);
        if (!verified) QFile::remove(job.file);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [guard, job, verified]() {
            if (!guard) return;
            if (verified) guard->applyUpdate(job);
            else guard->finishUpdate(UpdateCheckState::VerifyFailed);
        }, Qt::QueuedConnection);
    });
}

void UpdateController::applyUpdate(const UpdateJob& job) {
    if (job.kind != Platform::PackageKind::AppImage) {
        installSystemPackage(job);
        return;
    }
    const QDir dir = QFileInfo(job.appImage).dir();
    if (!dir.exists() || !QFileInfo(dir.absolutePath()).isWritable()) {
        keepUpdateFile(job, UpdateCheckState::SavedToDownloads);
        Zalos::Core::Fs::FileUtils::openLocalPath(QFileInfo(m_updateSavedPath).absolutePath());
        return;
    }
    replaceAppImage(job);
}

void UpdateController::replaceAppImage(const UpdateJob& job) {
    setUpdateState(UpdateCheckState::Installing);
    const QPointer<UpdateController> guard(this);
    QThreadPool::globalInstance()->start([guard, job]() {
        using Result = Platform::AppImageReplaceResult;
        QString error;
        const Result result = Platform::replaceAppImageFile(job.appImage, job.file, job.sha256, &error);
        if (result != Result::Failed) QFile::remove(job.file);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [guard, job, result]() {
            if (!guard) return;
            if (result == Result::Failed) {
                guard->keepUpdateFile(job, UpdateCheckState::InstallFailed);
                return;
            }
            guard->m_updateInstalledRestartRequired = result == Result::Replaced;
            guard->finishUpdate(result == Result::Replaced ? UpdateCheckState::InstalledRestartRequired
                                                           : UpdateCheckState::VerifyFailed);
        }, Qt::QueuedConnection);
    });
}

void UpdateController::installSystemPackage(const UpdateJob& job) {
    setUpdateState(UpdateCheckState::Installing);
    const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (pkexec.isEmpty()) {
        keepUpdateFile(job, UpdateCheckState::InstallFailed);
        Zalos::Core::Fs::FileUtils::openLocalPath(m_updateSavedPath);
        return;
    }
    const QString tool = job.kind == Platform::PackageKind::Deb ? QStringLiteral("apt-get") : QStringLiteral("dnf");
    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, job](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (status != QProcess::NormalExit || exitCode != 0) {
            keepUpdateFile(job, UpdateCheckState::InstallFailed);
            Zalos::Core::Fs::FileUtils::openLocalPath(m_updateSavedPath);
            return;
        }
        QFile::remove(job.file);
        m_updateInstalledRestartRequired = true;
        finishUpdate(UpdateCheckState::InstalledRestartRequired);
    });
    proc->start(pkexec, {tool, QStringLiteral("install"), QStringLiteral("-y"), job.file});
}

}
