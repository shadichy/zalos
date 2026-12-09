// Android FilePicker backed by the Storage Access Framework through
// PlatformBridge. SAF returns content:// URIs which the upload stack cannot
// read, so PlatformBridge copies each pick into cache/picked/ and hands back
// real file paths. The dialog is asynchronous (busy until the result lands).
#include "file_picker.h"

#include "android/android_bridge.h"

#include <QFileInfo>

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

FilePicker::FilePicker(QObject* parent) : QObject(parent) {}
FilePicker::~FilePicker() = default;

void FilePicker::setTitle(const QString& title) {
    if (m_title == title) return;
    m_title = title;
    emit titleChanged();
}

void FilePicker::setNameFilters(const QStringList& filters) {
    if (m_nameFilters == filters) return;
    m_nameFilters = filters;
    emit nameFiltersChanged();
}

void FilePicker::setFileMode(FileMode mode) {
    if (m_fileMode == mode) return;
    m_fileMode = mode;
    emit fileModeChanged();
}

void FilePicker::setCurrentFile(const QUrl& file) {
    if (m_currentFile == file) return;
    m_currentFile = file;
    emit currentFileChanged();
}

void FilePicker::setUnavailableHandler(std::function<void()> handler) {
    Q_UNUSED(handler)
}

void FilePicker::open() {
    if (m_busy) return;
    if (m_fileMode == SaveFile) {
        // v1: ACTION_CREATE_DOCUMENT + write-back is not wired yet.
        emit rejected();
        return;
    }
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

    const uint requestId = uint(s_nextRequestId++);
    setBusy(true);
    Android::bridge_internal::registerPicker(requestId, this);
    Android::pickFiles(requestId, mimes, m_fileMode == OpenFiles, false, m_title);
}

QList<FilePicker::Filter> FilePicker::parseNameFilters(const QStringList& nameFilters) {
    QList<Filter> filters;
    for (const QString& raw : nameFilters) {
        const int sep = raw.indexOf(QLatin1Char('('));
        if (sep <= 0) continue;
        Filter filter;
        filter.name = raw.left(sep).trimmed();
        QString patterns = raw.mid(sep + 1).trimmed();
        if (patterns.endsWith(QLatin1Char(')'))) patterns.chop(1);
        filter.patterns = patterns.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        filters << filter;
    }
    return filters;
}

QList<QUrl> FilePicker::urlsFromLines(const QByteArray& output) {
    QList<QUrl> urls;
    for (const QByteArray& line : output.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (!trimmed.isEmpty()) urls << QUrl::fromLocalFile(QString::fromLocal8Bit(trimmed));
    }
    return urls;
}

bool FilePicker::openWithPortal() { return false; }
bool FilePicker::openWithHelper() { return false; }

void FilePicker::finish(const QList<QUrl>& urls) {
    m_selectedFiles = urls;
    setBusy(false);
    if (urls.isEmpty()) emit rejected();
    else emit accepted();
    emit selectionChanged();
}

void FilePicker::setBusy(bool busy) {
    if (m_busy == busy) return;
    m_busy = busy;
    emit busyChanged();
}

void FilePicker::disconnectPortal() {}
void FilePicker::onPortalResponse(uint response, const QVariantMap& results) {
    Q_UNUSED(response)
    Q_UNUSED(results)
}

} // namespace Zalos::Core::Platform
