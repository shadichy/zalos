#include "media_controls_android.h"

namespace Zalos::Core::Platform {

MediaControls::MediaControls(QObject* parent) : QObject(parent) {}
MediaControls::~MediaControls() = default;

bool MediaControls::start() { return false; }

void MediaControls::update(Status status, const QString& title, qint64 durationMs, qint64 positionMs) {
    m_status = status;
    m_title = title;
    m_durationMs = durationMs;
    m_positionMs = positionMs;
}

QString MediaControls::statusName(Status status) {
    switch (status) {
        case Status::Playing: return QStringLiteral("Playing");
        case Status::Paused: return QStringLiteral("Paused");
        case Status::Stopped: return QStringLiteral("Stopped");
    }
    return QStringLiteral("Stopped");
}

QVariantMap MediaControls::metadataFor(const QString& title, qint64 durationMs) {
    return {{QStringLiteral("xesam:title"), title},
            {QStringLiteral("mpris:length"), qlonglong(durationMs) * 1000}};
}

QVariantMap MediaControls::diffProperties(const QVariantMap& before, const QVariantMap& after) {
    QVariantMap diff;
    for (auto it = after.constBegin(); it != after.constEnd(); ++it) {
        if (!before.contains(it.key()) || before.value(it.key()) != it.value()) diff.insert(it.key(), it.value());
    }
    return diff;
}

}
