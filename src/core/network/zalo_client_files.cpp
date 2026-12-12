#include "epoch_time.h"
#include "zalo_client_internal.h"
#include "bank_catalog.h"
#include "platform/app_settings.h"
#include "json_view.h"
#include "guarded_network_access_manager.h"

#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QImage>
#include <QImageReader>
#include <QThreadPool>
#include <QUuid>

#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif

#include <functional>

namespace Zalos::Core::Network {

using namespace Detail;

void ZaloClient::fetchBytes(const QString& url, std::function<void(const QByteArray&, const QString&)> done) {
    constexpr qint64 kMaxFetchBytes = 64LL * 1024 * 1024;
    const QUrl u(url);
    if (u.isLocalFile()) {
        QFile f(u.toLocalFile());
        if (!f.open(QIODevice::ReadOnly)) {
            done({}, QStringLiteral("local_file_error"));
            return;
        }
        if (f.size() > kMaxFetchBytes) {
            done({}, QStringLiteral("file_too_large"));
            return;
        }
        done(f.readAll(), QString());
        return;
    }
    const QString archivedLocal = m_mediaArchive ? m_mediaArchive->localPathForUrl(url) : QString();
    if (!archivedLocal.isEmpty()) {
        QFile f(archivedLocal);
        if (f.open(QIODevice::ReadOnly) && f.size() <= kMaxFetchBytes) {
            done(f.readAll(), QString());
            return;
        }
    }
    if (!UrlPolicy::isWebUrl(u)) {
        done({}, QStringLiteral("unsupported_url"));
        return;
    }
    QPointer<ZaloClient> guard(this);
    startGuardedGet(
        [guard](const QUrl& target) -> QNetworkReply* {
            if (!guard || !guard->m_apiClient || !guard->m_apiClient->session()) return nullptr;
            return guard->m_apiClient->session()->getWithCookies(target, true);
        },
        u, 0,
        [guard, done, kMaxFetchBytes](QNetworkReply* reply) {
            if (!guard) {
                reply->abort();
                reply->deleteLater();
                return;
            }
            auto tooLarge = std::make_shared<bool>(false);
            connect(reply, &QNetworkReply::downloadProgress, reply, [reply, tooLarge, kMaxFetchBytes](qint64 received, qint64 total) {
                if (*tooLarge) return;
                if (received > kMaxFetchBytes || (total > 0 && total > kMaxFetchBytes)) {
                    *tooLarge = true;
                    reply->abort();
                }
            });
            connect(reply, &QNetworkReply::finished, reply, [guard, reply, tooLarge, kMaxFetchBytes, done]() {
                reply->deleteLater();
                if (!guard) return;
                if (*tooLarge || reply->bytesAvailable() > kMaxFetchBytes) {
                    done({}, QStringLiteral("response_too_large"));
                    return;
                }
                if (reply->error() != QNetworkReply::NoError) {
                    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    done({}, http > 0 ? QStringLiteral("HTTP %1").arg(http) : reply->errorString());
                    return;
                }
                done(reply->readAll(), QString());
            });
        },
        [guard, done](const QString& error) {
            if (guard) done({}, error);
        });
}

QString ZaloClient::suggestedMediaFileName(const QString& url) const {
    const QUrl u(url);
    QString name = u.fileName();
    if (name.isEmpty() || !name.contains('.') || name.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) == 0) {
        const QString lower = url.toLower();
        const bool isVid = lower.contains(QLatin1String("video")) || lower.contains(QLatin1String(".mp4"))
                           || lower.contains(QLatin1String(".mov")) || lower.contains(QLatin1String(".webm"));
        name = QStringLiteral("zalo-%1.%2")
                   .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"),
                        isVid ? QStringLiteral("mp4") : QStringLiteral("jpg"));
    }
    return name;
}

QString ZaloClient::suggestedMediaSaveUrl(const QString& url) const {
#ifdef ZALOS_PLATFORM_ANDROID
    // Scoped storage: suggest a name; the SAF SaveFile dialog decides the real
    // location (write-back goes through the bridge once the download lands).
    Q_UNUSED(url)
    return QUrl::fromLocalFile(QDir(Platform::Android::externalFilesDir(QStringLiteral("Download")))
                                   .filePath(suggestedMediaFileName(url)))
        .toString();
#else
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty() || !QDir(dir).exists()) dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty()) dir = QDir::homePath();
    return QUrl::fromLocalFile(QDir(dir).filePath(suggestedMediaFileName(url))).toString();
#endif
}

QString ZaloClient::downloadFileUrl(const QString& fileName) const {
    return QUrl::fromLocalFile(QDir(downloadDirectory()).filePath(fileName)).toString();
}

QString ZaloClient::annotatedImageTempPath() const {
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    QDir().mkpath(base);
    return QDir(base).filePath(QStringLiteral("annotated-copy.png"));
}

QString ZaloClient::blankDrawingUrl(const QString& colorHex) const {
    QColor color(colorHex);
    if (!color.isValid()) color = Qt::white;
    QImage canvas(960, 640, QImage::Format_RGB32);
    canvas.fill(color);
    const QString path = doodleTempPath();
    if (!canvas.save(path, "PNG")) return {};
    return QUrl::fromLocalFile(path).toString();
}

void ZaloClient::cropDrawingBackground(const QString& sourceUrl, qreal x, qreal y, qreal w, qreal h) {
    constexpr qint64 kMaxSourcePixels = 40000000;
    const QUrl source(sourceUrl);
    const QString path = source.isLocalFile() ? source.toLocalFile() : sourceUrl;
    if (path.isEmpty() || !(w > 0) || !(h > 0)) {
        emit notice(L("Không đọc được ảnh nền đã chọn.", "Couldn't read the selected background picture."));
        return;
    }
    const QString dest = doodleTempPath();
    QPointer<ZaloClient> self(this);
    runOffThread([path, dest, x, y, w, h]() {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > kMaxSourcePixels) return false;
        const QImage source = reader.read();
        if (source.isNull()) return false;
        const QRect rect = QRect(qRound(x * source.width()), qRound(y * source.height()),
                                 qRound(w * source.width()), qRound(h * source.height()))
                               .intersected(source.rect());
        if (rect.isEmpty()) return false;
        const QImage canvas = source.copy(rect).scaled(960, 640, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return canvas.save(dest, "PNG");
    }, [self, dest](bool ok) {
        if (!self) return;
        if (!ok) {
            emit self->notice(self->L("Không dùng được ảnh nền này.", "Couldn't use this background picture."));
            return;
        }
        emit self->drawingBackgroundReady(QUrl::fromLocalFile(dest).toString());
    });
}

QString ZaloClient::doodleTempPath() const {
    const QString dir = Platform::StorageManager::privateTempDir();
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("doodle-%1.png").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
}

void ZaloClient::saveMediaTo(const QString& url, const QString& destinationFileUrl) {
    const QString dest = QUrl(destinationFileUrl).isLocalFile() ? QUrl(destinationFileUrl).toLocalFile() : destinationFileUrl;
    if (url.isEmpty() || dest.isEmpty()) {
        emit notice(L("Không lưu được tệp đa phương tiện", "Couldn't save the media file"));
        return;
    }
    downloadToFile(url, dest, [this, dest](const QString& error) {
        if (!error.isEmpty()) {
            emit notice(L("Không lưu được tệp đa phương tiện", "Couldn't save the media file")
                        + (error.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(friendlyError(error))));
            return;
        }
#ifdef ZALOS_PLATFORM_ANDROID
        // If dest came from the SAF SaveFile dialog, flush the finished file
        // into the content:// document the user created.
        Platform::Android::writeBackSavedFile(dest);
#endif
        emit notice(L("Đã lưu vào ", "Saved to ") + dest);
    });
}

void ZaloClient::copyImage(const QString& url) {
    fetchBytes(url, [this](const QByteArray& data, const QString& error) {
        QImage image;
        if (error.isEmpty() && Media::MediaUtils::isAllowedImageBytes(data)) image.loadFromData(data);
        if (image.isNull()) {
            emit notice(L("Không sao chép được ảnh.", "Couldn't copy the picture."));
            return;
        }
        QGuiApplication::clipboard()->setImage(image);
        emit notice(L("Đã sao chép ảnh.", "Picture copied."));
    });
}

void ZaloClient::openFileMessage(const QString& url, const QString& fileName) {
    openRemoteFile(url, fileName, L("File không còn tồn tại trên hệ thống", "The file no longer exists on the server"), true);
}

void ZaloClient::downloadFileMessage(const QString& url, const QString& fileName) {
    openRemoteFile(url, fileName, L("File không còn tồn tại trên hệ thống", "The file no longer exists on the server"), false);
}

bool ZaloClient::isVideoFileName(const QString& nameOrUrl) {
    auto hasExt = [](const QString& s) {
        static const QStringList kExts{
            QStringLiteral(".mp4"), QStringLiteral(".mov"), QStringLiteral(".webm"),
            QStringLiteral(".mkv"), QStringLiteral(".m4v")
        };
        const QString trimmed = s.trimmed();
        for (const QString& ext : kExts) {
            if (trimmed.endsWith(ext, Qt::CaseInsensitive)) return true;
        }
        return false;
    };
    return hasExt(nameOrUrl) || hasExt(QUrl(nameOrUrl).path());
}

void ZaloClient::prepareVideoPlayback(const QString& url) {
    if (url.isEmpty()) {
        emit videoPlaybackReady(url, QString(), QStringLiteral("empty_url"));
        return;
    }
    const QUrl parsed(url);
    if (parsed.isLocalFile() || (!parsed.scheme().startsWith(QLatin1String("http"), Qt::CaseInsensitive) && QFileInfo::exists(url))) {
        const QString localPath = parsed.isLocalFile() ? parsed.toLocalFile() : url;
        if (QFileInfo::exists(localPath)) {
            emit videoPlaybackReady(url, QUrl::fromLocalFile(localPath).toString(), QString());
        } else {
            emit videoPlaybackReady(url, QString(), QStringLiteral("local_file_missing"));
        }
        return;
    }
    const QString archivedVideo = m_mediaArchive ? m_mediaArchive->localPathForUrl(url) : QString();
    if (!archivedVideo.isEmpty() && QFileInfo::exists(archivedVideo)) {
        emit videoPlaybackReady(url, QUrl::fromLocalFile(archivedVideo).toString(), QString());
        return;
    }
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/videos");
    QDir().mkpath(cacheDir);
    QString suffix = QFileInfo(parsed.path()).suffix().toLower();
    static const QStringList kVideoExts{QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("webm"),
                                        QStringLiteral("mkv"), QStringLiteral("m4v")};
    if (!kVideoExts.contains(suffix)) suffix = QStringLiteral("mp4");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString cachePath = cacheDir + QLatin1Char('/') + hash + QLatin1Char('.') + suffix;
    const QFileInfo existing(cachePath);
    if (existing.exists() && existing.size() > 0) {
        emit videoPlaybackReady(url, QUrl::fromLocalFile(cachePath).toString(), QString());
        return;
    }
    const QString key = QStringLiteral("video:") + hash;
    if (m_downloadsInFlight.contains(key)) return;
    m_downloadsInFlight.insert(key);
    downloadToFile(url, cachePath, [this, url, cachePath, key](const QString& error) {
        m_downloadsInFlight.remove(key);
        if (!error.isEmpty()) {
            emit videoPlaybackReady(url, QString(), error);
            return;
        }
        emit videoPlaybackReady(url, QUrl::fromLocalFile(cachePath).toString(), QString());
    });
}

bool ZaloClient::isGoneError(const QString& error) {
    return error == QLatin1String("HTTP 403") || error == QLatin1String("HTTP 404") || error == QLatin1String("HTTP 410");
}

void ZaloClient::openRemoteFile(const QString& url, const QString& fileName, const QString& goneText, bool openAfter) {
    if (url.isEmpty()) {
        emit notice(L("Tệp này không còn đường dẫn tải.", "This file has no download link."));
        return;
    }
    const QString key = QStringLiteral("downloadIndex/")
                        + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString known = knownDownloadPath(key);
    if (!known.isEmpty() && QFileInfo::exists(known)) {
        if (openAfter) {
            openLocalFile(known);
        } else {
            emit notice(L("Tệp đã có tại ", "File is already saved at ") + known);
        }
        return;
    }
    const QString archivedFile = m_mediaArchive ? m_mediaArchive->localPathForUrl(url) : QString();
    const bool hasArchived = !archivedFile.isEmpty() && QFileInfo::exists(archivedFile);
    if (hasArchived && openAfter) {
        openLocalFile(archivedFile);
        return;
    }
    const auto startDownload = [this, url, fileName, goneText, openAfter, key]() {
        if (m_downloadsInFlight.contains(key)) {
            emit notice(L("Tệp đang được tải, vui lòng chờ...", "The file is still downloading..."));
            return;
        }
        const QString dir = downloadDirectory();
        QDir().mkpath(dir);
        QString safe = QFileInfo(fileName).fileName();
        if (safe.isEmpty()) safe = suggestedMediaFileName(url);
        const QString path = uniqueFilePath(dir, safe);
        m_downloadsInFlight.insert(key);
        m_downloadProgress.insert(url, 0.0);
        bumpFileStates();
        emit notice(L("Đang tải ", "Downloading ") + QFileInfo(path).fileName() + "...");
        downloadToFile(url, path, [this, url, path, key, goneText, openAfter](const QString& error) {
            m_downloadsInFlight.remove(key);
            m_downloadProgress.remove(url);
            bumpFileStates();
            if (isGoneError(error)) {
                emit notice(goneText);
                return;
            }
            if (!error.isEmpty()) {
                emit notice(L("Tải tệp thất bại", "Download failed") + " (" + friendlyError(error) + ")");
                return;
            }
            rememberDownload(key, path);
            bumpFileStates();
            emit notice(L("Đã tải về ", "Downloaded to ") + path);
            if (openAfter) openLocalFile(path);
        }, [this, url](qint64 received, qint64 total) {
            if (total <= 0) return;
            const double ratio = qBound(0.0, double(received) / double(total), 1.0);
            if (int(ratio * 20) == int(m_downloadProgress.value(url, -1.0) * 20)) return;
            m_downloadProgress.insert(url, ratio);
            bumpFileStates();
        });
    };
    if (!hasArchived) {
        startDownload();
        return;
    }
    if (m_downloadsInFlight.contains(key)) {
        emit notice(L("Tệp đang được tải, vui lòng chờ...", "The file is still downloading..."));
        return;
    }
    const QString dir = downloadDirectory();
    QDir().mkpath(dir);
    QString safe = QFileInfo(fileName).fileName();
    if (safe.isEmpty()) safe = suggestedMediaFileName(url);
    const QString destPath = uniqueFilePath(dir, safe);
    m_downloadsInFlight.insert(key);
    QPointer<ZaloClient> self(this);
    runOffThread([archivedFile, destPath]() { return QFile::copy(archivedFile, destPath); },
                 [self, key, destPath, startDownload](bool copied) {
                     if (!self) return;
                     self->m_downloadsInFlight.remove(key);
                     if (!copied) {
                         startDownload();
                         return;
                     }
                     self->rememberDownload(key, destPath);
                     self->bumpFileStates();
                     emit self->notice(self->L("Đã tải về ", "Downloaded to ") + destPath);
                 });
}

void ZaloClient::bumpFileStates() {
    ++m_fileStateRevision;
    emit fileStatesChanged();
}

QVariantMap ZaloClient::fileState(const QString& url) const {
    QVariantMap out;
    if (url.isEmpty()) return out;
    const auto progress = m_downloadProgress.constFind(url);
    out.insert(QStringLiteral("downloading"), progress != m_downloadProgress.constEnd());
    out.insert(QStringLiteral("progress"), progress != m_downloadProgress.constEnd() ? *progress : 0.0);
    const QString key = QStringLiteral("downloadIndex/")
                        + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString known = knownDownloadPath(key);
    out.insert(QStringLiteral("path"), !known.isEmpty() && QFileInfo::exists(known) ? known : QString());
    return out;
}

void ZaloClient::ensureDownloadIndex() const {
    if (m_downloadIndexLoaded) return;
    m_downloadIndexLoaded = true;
    Platform::AppSettings::Scope settings(QStringLiteral("downloadIndex"));
    for (const QString& name : settings.childKeys()) {
        const QString path = settings.value(name).toString();
        if (!path.isEmpty() && QFileInfo::exists(path)) m_downloadIndex.insert(QStringLiteral("downloadIndex/") + name, path);
        else settings.remove(name);
    }
}

QString ZaloClient::knownDownloadPath(const QString& key) const {
    ensureDownloadIndex();
    return m_downloadIndex.value(key);
}

void ZaloClient::rememberDownload(const QString& key, const QString& path) {
    ensureDownloadIndex();
    m_downloadIndex.insert(key, path);
    Platform::AppSettings::setValue(key, path);
}

QString ZaloClient::downloadDirectory() const {
    const QString chosen = Platform::AppSettings::value(QStringLiteral("settings/downloadDir")).toString();
    if (!chosen.isEmpty() && QFileInfo(chosen).isDir()) return chosen;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath("Zalos");
}

void ZaloClient::setDownloadDirectory(const QString& urlOrPath) {
    const QUrl u(urlOrPath);
    const QString path = u.isLocalFile() ? u.toLocalFile() : urlOrPath;
    Platform::AppSettings::Scope settings;
    if (path.isEmpty()) settings.remove(QStringLiteral("settings/downloadDir"));
    else if (QFileInfo(path).isDir()) settings.setValue(QStringLiteral("settings/downloadDir"), path);
    else return;
    emit settingsChanged();
}

void ZaloClient::revealFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        emit notice(L("Không tìm thấy tệp trên máy.", "The file wasn't found on this computer."));
        return;
    }
#ifdef ZALOS_PLATFORM_ANDROID
    openLocalFile(path);
#else
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                      QStringLiteral("/org/freedesktop/FileManager1"),
                                                      QStringLiteral("org.freedesktop.FileManager1"),
                                                      QStringLiteral("ShowItems"));
    msg << QStringList{QUrl::fromLocalFile(path).toString()} << QString();
    const QString dir = QFileInfo(path).absolutePath();
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, dir]() {
        watcher->deleteLater();
        if (QDBusPendingReply<>(*watcher).isError()) openLocalFile(dir);
    });
#endif
}

QString ZaloClient::uniqueFilePath(const QString& dir, const QString& fileName) {
    const QString name = fileName.isEmpty() ? QStringLiteral("file") : fileName;
    QString candidate = QDir(dir).filePath(name);
    if (!QFileInfo::exists(candidate)) return candidate;
    const QFileInfo info(name);
    const QString base = info.completeBaseName().isEmpty() ? name : info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() || info.completeBaseName().isEmpty() ? QString() : "." + info.suffix();
    for (int n = 1; n < 10000; ++n) {
        candidate = QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(suffix));
        if (!QFileInfo::exists(candidate)) return candidate;
    }
    return QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(base, QString::number(QDateTime::currentMSecsSinceEpoch()), suffix));
}

void ZaloClient::downloadToFile(const QString& url, const QString& path, std::function<void(const QString& error)> done,
                                std::function<void(qint64, qint64)> progress) {
    if (m_mediaArchive) {
        const QString archived = m_mediaArchive->localPathForUrl(url);
        if (!archived.isEmpty() && QFile::exists(archived)) {
            runOffThread(
                [archived, path]() {
                    QFile::remove(path);
                    return QFile::copy(archived, path) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
                },
                [done](bool copied) { done(copied ? QString() : QStringLiteral("local_file_error")); });
            return;
        }
    }
    const QUrl u(url);
    if (u.isLocalFile()) {
        const QString source = u.toLocalFile();
        runOffThread(
            [source, path]() {
                QFile::remove(path);
                return QFile::copy(source, path) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
            },
            [done](bool copied) { done(copied ? QString() : QStringLiteral("local_file_error")); });
        return;
    }
    if (!UrlPolicy::isWebUrl(u)) {
        done(QStringLiteral("unsupported_url"));
        return;
    }
    auto out = std::make_shared<QSaveFile>(path);
    if (!out->open(QIODevice::WriteOnly)) {
        done(QStringLiteral("local_file_error"));
        return;
    }
    auto writeFailed = std::make_shared<bool>(false);
    QPointer<ZaloClient> guard(this);
    startGuardedGet(
        [guard](const QUrl& target) -> QNetworkReply* {
            if (!guard || !guard->m_apiClient || !guard->m_apiClient->session()) return nullptr;
            return guard->m_apiClient->session()->getWithCookies(target, true);
        },
        u, 0,
        [guard, out, writeFailed, done, progress](QNetworkReply* reply) {
            if (!guard) {
                reply->abort();
                reply->deleteLater();
                out->cancelWriting();
                return;
            }
            if (progress) connect(reply, &QNetworkReply::downloadProgress, guard, progress);
            connect(reply, &QNetworkReply::readyRead, reply, [reply, out, writeFailed]() {
                const QByteArray chunk = reply->readAll();
                if (*writeFailed || chunk.isEmpty()) return;
                if (out->write(chunk) != chunk.size()) {
                    *writeFailed = true;
                    reply->abort();
                }
            });
            connect(reply, &QNetworkReply::finished, reply, [guard, reply, out, writeFailed, done]() {
                reply->deleteLater();
                if (!guard) {
                    out->cancelWriting();
                    return;
                }
                const QByteArray tail = reply->readAll();
                if (!*writeFailed && !tail.isEmpty() && out->write(tail) != tail.size()) *writeFailed = true;
                if (*writeFailed) {
                    out->cancelWriting();
                    done(QStringLiteral("local_file_error"));
                    return;
                }
                if (reply->error() != QNetworkReply::NoError) {
                    out->cancelWriting();
                    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    done(http > 0 ? QStringLiteral("HTTP %1").arg(http) : reply->errorString());
                    return;
                }
                done(out->commit() ? QString() : QStringLiteral("local_file_error"));
            });
        },
        [guard, out, done](const QString& error) {
            out->cancelWriting();
            if (guard) done(error);
        });
}

}
