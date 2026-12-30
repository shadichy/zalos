#pragma once
// Android replacement for the MPRIS D-Bus media controls.
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Zalos::Core::Platform {

class MediaControls : public QObject {
    Q_OBJECT

public:
    enum class Status { Stopped, Playing, Paused };

    explicit MediaControls(QObject* parent = nullptr);
    ~MediaControls() override;

    bool start();
    bool isRegistered() const { return false; }

    void update(Status status, const QString& title, qint64 durationMs, qint64 positionMs);

    static QString statusName(Status status);
    static QVariantMap metadataFor(const QString& title, qint64 durationMs);
    static QVariantMap diffProperties(const QVariantMap& before, const QVariantMap& after);

    QString currentStatusName() const { return statusName(m_status); }
    QVariantMap currentMetadata() const { return metadataFor(m_title, m_durationMs); }
    qlonglong currentPositionUs() const { return qlonglong(m_positionMs) * 1000; }
    bool hasTrack() const { return !m_title.isEmpty(); }

Q_SIGNALS:
    void playRequested();
    void pauseRequested();
    void playPauseRequested();
    void stopRequested();
    void seekRequested(qint64 offsetMs);
    void setPositionRequested(qint64 positionMs);

private:
    Status m_status{Status::Stopped};
    QString m_title;
    qint64 m_durationMs{0};
    qint64 m_positionMs{0};
};

}
