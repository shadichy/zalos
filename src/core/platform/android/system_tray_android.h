#pragma once
// Android replacement for the DBus StatusNotifierItem tray.
// Keeps the public surface main.cpp / ZaloClient rely on; all desktop-only
// entry points are safe no-ops.
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace Zalos::Core::Platform {

class SystemTrayController : public QObject {
    Q_OBJECT
    QML_ANONYMOUS

public:
    static inline SystemTrayController* s_instance = nullptr;
    explicit SystemTrayController(QObject* parent = nullptr);
    ~SystemTrayController() override;

    static void registerDbusTypes() {}
    static bool isSystemTrayAvailable() { return false; }
    static QByteArray toSniArgb32(const QImage& image);

    bool cachedAvailable() const { return false; }
    void seedAvailabilitySync() {}

    void setUnreadCount(int count, bool hasMentions = false, bool mutedOnly = false);
    void setHasMentions(bool hasMentions);
    void setOffline(bool offline);
    bool offline() const { return m_offline; }
    static QStringList launcherDesktopFiles() { return {}; }
    static QImage dimmedImage(const QImage& source) { return source; }
    void setIconAppearance(bool monochrome, bool panelDark);
    void setAntiPeeking(bool on);
    void setHideStrangers(bool on);
    void setNotificationsEnabled(bool on);
    void setLocked(bool locked);
    void setLanguage(const QString& lang);
    void setWindowVisible(bool visible);
    void setCallState(const QString& phase, const QString& peerName, bool isVideo,
                      bool muted, bool speakerOff, bool cameraOn, bool screenShareOn);
    void shutdown();
    QString callPhase() const { return m_callPhase; }
    QString toolTip() const { return {}; }
    bool isVisible() const { return false; }
    QImage badgeImage() const { return {}; }
    uint menuRevision() const { return 0; }
    void activateFromHost() { emit toggleWindowRequested(); }

signals:
    void availabilityChanged();
    void toggleWindowRequested();
    void quitRequested();
    void markAllReadRequested();
    void antiPeekingToggled(bool on);
    void hideStrangersToggled(bool on);
    void notificationsToggled(bool on);
    void openSettingsRequested();
    void showCallWindowRequested();
    void acceptCallRequested(bool withoutCamera);
    void rejectCallRequested();
    void hangupCallRequested();
    void toggleCallMuteRequested();
    void toggleCallSpeakerRequested();
    void toggleCallCameraRequested();
    void toggleCallScreenShareRequested();

public slots:
    void showMessage(const QString& title, const QString& message);

private:
    int m_unreadCount{0};
    bool m_offline{false};
    QString m_callPhase;
    QString m_callPeerName;
    QString m_language{QStringLiteral("vi")};
};

}
