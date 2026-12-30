// Android FilePicker backed by the Storage Access Framework through
// PlatformBridge. SAF returns content:// URIs which the upload stack cannot
// read, so PlatformBridge copies each pick into cache/picked/ and hands back
// real file paths. The dialog is asynchronous (busy until the result lands).
// Save mode issues ACTION_CREATE_DOCUMENT and the finished download is flushed
// back into the chosen document by writeBackSavedFile().
#include "file_picker.h"

#include "android/android_bridge.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace Zalos::Core::Platform {

namespace {
quint64 s_nextRequestId = 1;

QString mimeForPattern(const QString& pattern) {
    const QString p = pattern.toLower();
    if (p == "*.jpg" || p == "*.jpeg" || p == "*.png" || p == "*.webp" || p == "*.gif" || p == "*.heic"
        || p == "*.bmp")
        return QStringLiteral("image/*");
    if (p == "*.mp4" || p == "*.mkv" || p == "*.webm" || p == "*.avi" || p == "*.mov")
        return QStringLiteral("video/*");
    if (p == "*.mp3" || p == "*.ogg" || p == "*.m4a" || p == "*.wav" || p == "*.flac" || p == "*.opus"
        || p == "*.amr" || p == "*.aac")
        return QStringLiteral("audio/*");
    if (p == "*.pdf") return QStringLiteral("application/pdf");
    if (p == "*.doc" || p == "*.docx" || p == "*.odt" || p == "*.rtf" || p == "*.txt")
        return QStringLiteral("application/*");
    return QStringLiteral("*/*");
}
} // namespace

FilePicker::~FilePicker() = default;

bool FilePicker::openWithPortal() {
    QStringList mimes;
    const QList<Filter> filters = parseNameFilters(m_nameFilters);
    for (const Filter& filter : filters) {
        for (const QString& pattern : filter.patterns) {
            const QString mime = mimeForPattern(pattern);
            if (!mimes.contains(mime)) mimes << mime;
        }
    }
    if (mimes.isEmpty()) mimes << QStringLiteral("*/*");
    // Simplify: a pure image/audio/video filter set collapses to one family.
    if (mimes.size() > 1) mimes.removeAll(QStringLiteral("*/*"));

    const bool save = m_fileMode == SaveFile;
    if (save) {
        // Photos and videos are pushed straight into the gallery by MediaSaver
        // (MediaStore), so they need no destination dialog: stage the download
        // in the cache and accept with that path.
        const QString local = m_currentFile.isLocalFile() ? m_currentFile.toLocalFile()
                                                          : m_currentFile.toString();
        const QString name = QFileInfo(local).fileName();
        const QString lower = name.toLower();
        const bool media = lower.endsWith(".jpg") || lower.endsWith(".jpeg") || lower.endsWith(".png")
                || lower.endsWith(".webp") || lower.endsWith(".gif") || lower.endsWith(".mp4")
                || lower.endsWith(".mkv") || lower.endsWith(".webm") || lower.endsWith(".mov");
        if (media && !name.isEmpty()) {
            const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                                    .filePath(QStringLiteral("save"));
            QDir().mkpath(dir);
            finish({QUrl::fromLocalFile(QDir(dir).filePath(name))});
            return true;
        }
    }
    // Save mode: ACTION_CREATE_DOCUMENT. The picker result is a local staging
    // path plus the content:// document the user chose; the download writes to
    // the staging path and writeBackSavedFile() flushes it into the document.
    QString suggestedName;
    if (save) {
        const QString local = m_currentFile.isLocalFile() ? m_currentFile.toLocalFile()
                                                          : m_currentFile.toString();
        suggestedName = QFileInfo(local).fileName();
        // Derive the mime from the name the caller suggested when no filters
        // were supplied, so the chooser offers the right type.
        if (mimes == QStringList{QStringLiteral("*/*")} && !suggestedName.isEmpty()) {
            const QString derived = mimeForPattern(QStringLiteral("*.") + QFileInfo(suggestedName).suffix().toLower());
            if (derived != QLatin1String("*/*")) mimes = QStringList{derived};
        }
    }

    const uint requestId = uint(s_nextRequestId++);
    Android::bridge_internal::registerPicker(requestId, this);
    Android::pickFiles(requestId, mimes, m_fileMode == OpenFiles, save, suggestedName);
    return true;
}

void FilePicker::onPortalResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

bool FilePicker::openWithHelper() { return false; }

void FilePicker::disconnectPortal() {}

} // namespace Zalos::Core::Platform
