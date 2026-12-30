#include "media_saver.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_bridge.h"
#endif

#include "base/app_settings.h"
#include "base/file_name_policy.h"
#include "file_transfers.h"
#include "fs/file_utils.h"
#include "media/media_utils.h"
#include "base/text_fold.h"
#include "base/memory_tuning.h"
#include "platform/storage_manager.h"
#include "base/url_policy.h"
#include "message_parse_helpers.h"

#include <QClipboard>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <utility>

namespace Zalos::Core::Network {

using namespace Detail;

namespace {

const QString kLastSaveDir = QStringLiteral("settings/lastSaveDir");

QString lastSaveDirectory() {
    const QString dir = AppSettings::value(kLastSaveDir).toString();
    return !dir.isEmpty() && QFileInfo(dir).isDir() ? dir : QString();
}

void rememberSaveDirectory(const QString& filePath) {
    if (Fs::FileUtils::sandboxed()) return;
    const QString dir = QFileInfo(filePath).absolutePath();
    if (QFileInfo(dir).isDir()) AppSettings::setValue(kLastSaveDir, dir);
}

QString mediaSaveDirectory() {
    const QString last = lastSaveDirectory();
    if (!last.isEmpty()) return last;
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty() || !QDir(dir).exists()) dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty()) dir = QDir::homePath();
    return dir;
}

}

struct MediaSaver::Batch {
    struct Item {
        QString url;
        QString name;
        bool isVideo{false};
        bool isFile{false};
    };
    QList<Item> items;
    QString dir;
    int next{0};
    int saved{0};
    int keptOriginal{0};
    bool mixed{false};
    QString lastError;
};

MediaSaver::MediaSaver(Hooks hooks, FileTransfers* files, QObject* parent)
    : SessionService(hooks, parent), m_hooks(std::move(hooks)), m_files(files) {
    connect(m_files, &FileTransfers::directoryChanged, this, []() {
        AppSettings::Scope settings;
        settings.remove(kLastSaveDir);
    });
}

void MediaSaver::prepareSave(const QString& url, const QString& name) {
    const quint64 seq = ++m_prepareSeq;
    const QPointer<MediaSaver> guard(this);
    m_files->checkAvailable(url, FileTransfers::Origin::Message, [guard, seq, url, name](const QString& error) {
        if (!guard || seq != guard->m_prepareSeq) return;
        if (FileTransfers::isGoneError(error)) {
            guard->notice(guard->t("File không còn tồn tại trên hệ thống", "The file no longer exists on the server"));
            return;
        }
        emit guard->saveReady(url, name);
    });
}

QString MediaSaver::fileSaveUrl(const QString& name) const {
    const QString safe = FileNamePolicy::sanitize(name);
    const QString last = lastSaveDirectory();
    return last.isEmpty() ? m_files->fileUrl(safe) : QUrl::fromLocalFile(QDir(last).filePath(safe)).toString();
}

QString MediaSaver::photoFileName(const QString& url) {
    const QFileInfo name(FileTransfers::mediaFileName(url));
    if (name.suffix().compare(QLatin1String("jxl"), Qt::CaseInsensitive) != 0) return name.fileName();
    return name.completeBaseName() + QStringLiteral(".jpg");
}

QString MediaSaver::mediaSaveUrl(const QString& url) const {
    return QUrl::fromLocalFile(QDir(mediaSaveDirectory()).filePath(FileTransfers::mediaFileName(url))).toString();
}

QString MediaSaver::photoSaveUrl(const QString& url) const {
    return QUrl::fromLocalFile(QDir(mediaSaveDirectory()).filePath(photoFileName(url))).toString();
}

QString MediaSaver::editedPhotoSaveUrl(const QString& url) const {
    return QUrl::fromLocalFile(Media::MediaUtils::availableTimestampedPath(
        mediaSaveDirectory(), photoFileName(url), QDateTime::currentDateTime())).toString();
}

QString MediaSaver::viewerSaveUrl(const QString& url, bool drawnOn, bool isVideo) const {
    if (isVideo) return mediaSaveUrl(url);
    return drawnOn ? editedPhotoSaveUrl(url) : photoSaveUrl(url);
}

QString MediaSaver::annotatedImagePath() const {
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    QDir().mkpath(base);
    return QDir(base).filePath(QStringLiteral("annotated-copy.png"));
}

QString MediaSaver::doodlePath() const {
    const QString dir = Platform::StorageManager::privateTempDir();
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("doodle-%1.png").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
}

QString MediaSaver::blankDrawing(const QString& colorHex) const {
    QColor color(colorHex);
    if (!color.isValid()) color = Qt::white;
    QImage canvas(960, 640, QImage::Format_RGB32);
    canvas.fill(color);
    const QString path = doodlePath();
    if (!canvas.save(path, "PNG")) return {};
    return QUrl::fromLocalFile(path).toString();
}

void MediaSaver::cropDrawing(const QString& sourceUrl, qreal x, qreal y, qreal w, qreal h) {
    constexpr qint64 kMaxSourcePixels = 40000000;
    const QUrl source(sourceUrl);
    const QString path = source.isLocalFile() ? source.toLocalFile() : sourceUrl;
    if (path.isEmpty() || !(w > 0) || !(h > 0)) {
        notice(t("Không đọc được ảnh nền đã chọn.", "Couldn't read the selected background picture."));
        return;
    }
    const QString dest = doodlePath();
    QPointer<MediaSaver> self(this);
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
            self->notice(self->t("Không dùng được ảnh nền này.", "Couldn't use this background picture."));
            return;
        }
        emit self->drawingReady(QUrl::fromLocalFile(dest).toString());
    });
}

void MediaSaver::saveMedia(const QString& url, const QString& destinationFileUrl) {
    const QString dest = QUrl(destinationFileUrl).isLocalFile() ? QUrl(destinationFileUrl).toLocalFile() : destinationFileUrl;
    if (url.isEmpty() || dest.isEmpty()) {
        notice(t("Không lưu được tệp đa phương tiện", "Couldn't save the media file"));
        return;
    }
    rememberSaveDirectory(dest);
    m_files->download(url, dest, FileTransfers::Origin::Message, [this, dest](const QString& error) {
        if (!error.isEmpty()) {
            notice(t("Không lưu được tệp đa phương tiện", "Couldn't save the media file")
                        + QStringLiteral(" (%1)").arg(err(error, 0)));
            return;
        }
#ifdef ZALOS_PLATFORM_ANDROID
        // Photos and videos go straight into the gallery (no SAF dialog).
        if (Platform::Android::saveMediaToGallery(dest, QFileInfo(dest).fileName())) {
            QFile::remove(dest);
            notice(t("Đã lưu vào thư viện ảnh", "Saved to your gallery"));
            return;
        }
#endif
        notice(t("Đã lưu vào ", "Saved to ") + dest);
    });
}

void MediaSaver::exportPhoto(const QString& url, const QString& path, std::function<void(const PhotoExport&)> done) {
    const QPointer<MediaSaver> guard(this);
    const auto saveOriginal = [guard, url, path, done]() {
        if (!guard) return;
        guard->m_files->download(url, path, FileTransfers::Origin::Message, [path, done](const QString& error) {
            if (!error.isEmpty()) {
                done(PhotoExport{error, QString(), false});
                return;
            }
            auto finalPath = std::make_shared<QString>(path);
            runOffThread(
                [path, finalPath]() {
                    const Zalos::Core::ThreadHeapRelease heapRelease;
                    *finalPath = Media::MediaUtils::matchPhotoToSuffix(path);
                    return true;
                },
                [path, finalPath, done](bool) { done(PhotoExport{QString(), *finalPath, *finalPath != path}); });
        });
    };
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool wantsJpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    const QString jpegUrl = wantsJpeg ? UrlPolicy::jpegVariant(url) : QString();
    if (jpegUrl.isEmpty()) {
        saveOriginal();
        return;
    }
    m_files->download(jpegUrl, path, FileTransfers::Origin::Message, [path, done, saveOriginal](const QString& error) {
        if (error.isEmpty()) {
            if (Media::MediaUtils::imageFormatOf(path) == "jpeg") {
                done(PhotoExport{QString(), path, false});
                return;
            }
            QFile::remove(path);
        }
        saveOriginal();
    });
}

void MediaSaver::savePhoto(const QString& url, const QString& destinationFileUrl) {
    QString dest = QUrl(destinationFileUrl).isLocalFile() ? QUrl(destinationFileUrl).toLocalFile() : destinationFileUrl;
    if (url.isEmpty() || dest.isEmpty()) {
        notice(t("Không lưu được ảnh", "Couldn't save the picture"));
        return;
    }
    rememberSaveDirectory(dest);
    const QFileInfo info(dest);
    if (info.suffix().isEmpty()) {
        dest = Fs::FileUtils::uniqueFilePath(info.absolutePath(),
                                             info.fileName() + QLatin1Char('.') + QFileInfo(photoFileName(url)).suffix());
    }
    const QPointer<MediaSaver> guard(this);
    exportPhoto(url, dest, [guard](const PhotoExport& result) {
        if (!guard) return;
        if (!result.error.isEmpty()) {
            guard->notice(guard->t("Không lưu được ảnh", "Couldn't save the picture")
                               + QStringLiteral(" (%1)").arg(guard->err(result.error, 0)));
            return;
        }
#ifdef ZALOS_PLATFORM_ANDROID
        // Photos go straight into the gallery (no SAF dialog).
        if (Platform::Android::saveMediaToGallery(result.path, QFileInfo(result.path).fileName())) {
            QFile::remove(result.path);
            guard->notice(guard->t("Đã lưu vào thư viện ảnh", "Saved to your gallery"));
            return;
        }
#endif
        guard->notice((result.keptOriginal
                                ? guard->t("Không đổi được định dạng, đã lưu ảnh gốc vào ",
                                           "Couldn't convert the picture, saved the original to ")
                                : guard->t("Đã lưu vào ", "Saved to "))
                           + result.path);
    });
}

void MediaSaver::saveAlbum(const QString& msgId) {
    QVariantList items;
    for (const QString& url : m_hooks.albumUrls(msgId)) items.append(QVariantMap{{QStringLiteral("url"), url}});
    saveBatch(items);
}

bool MediaSaver::saveMessages(const QStringList& msgIds) {
    const QVariantList items = m_hooks.messageItems(msgIds);
    if (!items.isEmpty()) return saveBatch(items);
    notice(t("Các tin nhắn đã chọn không có ảnh, video hay tệp để lưu",
             "The selected messages have no pictures, videos or files to save"));
    return false;
}

bool MediaSaver::saveBatch(const QVariantList& items) {
    auto batch = std::make_shared<Batch>();
    for (const QVariant& entry : items) {
        const QVariantMap map = entry.toMap();
        const QString url = map.value(QStringLiteral("url")).toString();
        if (url.isEmpty()) continue;
        const bool isVideo = map.value(QStringLiteral("isVideo")).toBool();
        const bool isFile = map.value(QStringLiteral("isFile")).toBool();
        batch->items.append({url, map.value(QStringLiteral("name")).toString(), isVideo, isFile});
        batch->mixed = batch->mixed || isVideo || isFile;
    }
    if (batch->items.isEmpty()) return false;
    if (m_batchActive) {
        notice(t("Đang lưu các mục trước, vui lòng chờ...", "Earlier items are still being saved..."));
        return false;
    }
    QString label = FileNamePolicy::sanitize(leftWhole(m_hooks.conversationName(), 60));
    while (label.startsWith(QLatin1Char('.'))) label.remove(0, 1);
    if (label.isEmpty()) label = QStringLiteral("Zalo");
    const QString root = m_files->directory();
    const QString name = label + QLatin1Char(' ') + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    QString dir = QDir(root).filePath(name);
    for (int n = 2; QFileInfo::exists(dir); ++n) dir = QDir(root).filePath(QStringLiteral("%1 (%2)").arg(name, QString::number(n)));
    if (!QDir().mkpath(dir)) {
        notice(t("Không tạo được thư mục để lưu", "Couldn't create a folder to save into"));
        return false;
    }
    batch->dir = dir;
    m_batchActive = true;
    notice(t("Đang lưu ", "Saving ") + QString::number(batch->items.size())
                + (batch->mixed ? t(" mục...", " items...") : t(" ảnh...", " pictures...")));
    runBatch(batch);
    return true;
}

void MediaSaver::runBatch(const std::shared_ptr<Batch>& batch) {
    if (batch->next >= batch->items.size()) {
        m_batchActive = false;
        finishBatch(*batch);
        return;
    }
    const Batch::Item item = batch->items.at(batch->next++);
    const int digits = qMax(2, int(QString::number(batch->items.size()).size()));
    const QPointer<MediaSaver> guard(this);
    const auto finished = [guard, batch](const PhotoExport& result) {
        if (!guard) return;
        if (result.error.isEmpty()) {
            ++batch->saved;
            if (result.keptOriginal) ++batch->keptOriginal;
        } else {
            batch->lastError = result.error;
        }
        QTimer::singleShot(0, guard.data(), [guard, batch]() {
            if (guard) guard->runBatch(batch);
        });
    };
    const auto fetch = [this, &item, &finished](const QString& path) {
        m_files->download(item.url, path, FileTransfers::Origin::Message,
                          [path, finished](const QString& error) { finished(PhotoExport{error, path, false}); });
    };
    if (item.isFile) {
        const QString given = FileNamePolicy::sanitize(item.name);
        fetch(Fs::FileUtils::uniqueFilePath(batch->dir, given.isEmpty() ? FileTransfers::mediaFileName(item.url) : given));
        return;
    }
    QString suffix = QFileInfo(item.isVideo ? FileTransfers::mediaFileName(item.url) : photoFileName(item.url)).suffix().toLower();
    if (item.isVideo && !FileNamePolicy::isVideoExt(suffix)) suffix = QStringLiteral("mp4");
    if (!item.isVideo && !FileNamePolicy::isImageExt(suffix)) suffix = QStringLiteral("jpg");
    const QString path = QDir(batch->dir).filePath(
        QStringLiteral("%1.%2").arg(QString::number(batch->next).rightJustified(digits, QLatin1Char('0')), suffix));
    if (!item.isVideo) {
        exportPhoto(item.url, path, finished);
        return;
    }
    fetch(path);
}

void MediaSaver::finishBatch(const Batch& batch) {
    if (batch.saved == 0) {
        QDir().rmdir(batch.dir);
        notice((batch.mixed ? t("Không lưu được mục nào", "Couldn't save any item")
                                    : t("Không lưu được ảnh nào", "Couldn't save any picture"))
                    + QStringLiteral(" (%1)").arg(err(batch.lastError, 0)));
        return;
    }
    const int total = int(batch.items.size());
    const QString count = batch.saved == total ? QString::number(total)
                                               : QStringLiteral("%1/%2").arg(QString::number(batch.saved), QString::number(total));
    QString text = t("Đã lưu ", "Saved ") + count
                   + (batch.mixed ? t(" mục vào ", total == 1 ? " item to " : " items to ")
                                     : t(" ảnh vào ", total == 1 ? " picture to " : " pictures to "))
                   + batch.dir;
    if (batch.keptOriginal > 0) {
        text += QStringLiteral(" (")
                + t("giữ định dạng gốc: ", "kept in the original format: ") + QString::number(batch.keptOriginal)
                + QLatin1Char(')');
    }
    notice(text);
}

void MediaSaver::copyImage(const QString& url) {
    const QPointer<MediaSaver> guard(this);
    m_files->fetchBytes(url, [guard](const QByteArray& data, const QString& error) {
        if (!error.isEmpty() || !Media::MediaUtils::isAllowedImageBytes(data)) {
            if (guard) guard->notice(guard->t("Không sao chép được ảnh.", "Couldn't copy the picture."));
            return;
        }
        QThreadPool::globalInstance()->start([guard, data]() {
            const Zalos::Core::ThreadHeapRelease heapRelease;
            QImage image;
            image.loadFromData(data);
            QObject* app = QCoreApplication::instance();
            if (!app) return;
            QMetaObject::invokeMethod(app, [guard, image]() {
                if (!guard) return;
                if (image.isNull()) {
                    guard->notice(guard->t("Không sao chép được ảnh.", "Couldn't copy the picture."));
                    return;
                }
                QGuiApplication::clipboard()->setImage(image);
                guard->notice(guard->t("Đã sao chép ảnh.", "Picture copied."));
            }, Qt::QueuedConnection);
        });
    });
}

}
