#include "system_tray_android.h"

namespace Zalos::Core::Platform {

SystemTrayController::SystemTrayController(QObject* parent) : QObject(parent) {
    s_instance = this;
}

SystemTrayController::~SystemTrayController() {
    if (s_instance == this) s_instance = nullptr;
}

QByteArray SystemTrayController::toSniArgb32(const QImage& image) {
    QImage img = image.convertToFormat(QImage::Format_ARGB32);
    return QByteArray(reinterpret_cast<const char*>(img.constBits()),
                      int(img.sizeInBytes()));
}

void SystemTrayController::setUnreadCount(int count, bool hasMentions, bool mutedOnly) {
    m_unreadCount = count;
    Q_UNUSED(hasMentions)
    Q_UNUSED(mutedOnly)
}

void SystemTrayController::setHasMentions(bool hasMentions) { Q_UNUSED(hasMentions) }

void SystemTrayController::setOffline(bool offline) { m_offline = offline; }

void SystemTrayController::setIconAppearance(bool monochrome, bool panelDark) { Q_UNUSED(monochrome) Q_UNUSED(panelDark) }
void SystemTrayController::setAntiPeeking(bool on) { Q_UNUSED(on) }
void SystemTrayController::setHideStrangers(bool on) { Q_UNUSED(on) }
void SystemTrayController::setNotificationsEnabled(bool on) { Q_UNUSED(on) }
void SystemTrayController::setLocked(bool locked) { Q_UNUSED(locked) }
void SystemTrayController::setLanguage(const QString& lang) { m_language = lang; }
void SystemTrayController::setWindowVisible(bool visible) { Q_UNUSED(visible) }

void SystemTrayController::setCallState(const QString& phase, const QString& peerName, bool isVideo,
                                        bool muted, bool speakerOff, bool cameraOn, bool screenShareOn) {
    m_callPhase = phase;
    m_callPeerName = peerName;
    Q_UNUSED(isVideo)
    Q_UNUSED(muted)
    Q_UNUSED(speakerOff)
    Q_UNUSED(cameraOn)
    Q_UNUSED(screenShareOn)
}

void SystemTrayController::shutdown() {}

void SystemTrayController::showMessage(const QString& title, const QString& message) {
    Q_UNUSED(title)
    Q_UNUSED(message)
}

}
