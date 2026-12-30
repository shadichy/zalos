#include "zalo_client_internal.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "platform/android/android_platform.h"
#endif
#include "app_preferences.h"
#include "call/call_bridge.h"
#include "models/rich_composer.h"
#include "platform/autostart.h"
#include "platform/multimedia_support.h"
#include "platform/render_settings.h"
#include "platform/system_tray.h"
#include "platform/theme_manager.h"
#include "platform/ui_state.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSysInfo>
#include <QUrl>

namespace Zalos::Core::Network {

using namespace Detail;

void ZaloClient::wireSettings() {
    m_settings = new AppPreferences(this);
    m_render = new Platform::RenderSettings(this);
    m_autostart = new Platform::Autostart([this](const QString& vi, const QString& en) { return L(vi, en); }, this);
    connect(m_autostart, &Platform::Autostart::notice, this, &ZaloClient::notice);
    connect(m_settings, &AppPreferences::hideStrangersChanged, this, [this]() {
        m_conversationModel->setHideStrangers(m_settings->hideStrangers());
        rebuildContacts();
    });
    connect(m_settings, &AppPreferences::rememberScrollPositionChanged, this, [this]() {
        if (m_settings->rememberScrollPosition()) return;
        m_scrollAnchors.clear();
    });
    connect(m_settings, &AppPreferences::chatBackgroundModeChanged, this, [this]() {
        emit currentConversationBackgroundChanged();
        if (m_settings->chatBackgroundMode() == QLatin1String("avatar") && !currentConversationIsGroup()) requestFullAvatar(m_currentConvId);
        emit callBackgroundAvatarChanged();
    });
    connect(m_settings, &AppPreferences::chatBackgroundImageChanged, this, &ZaloClient::currentConversationBackgroundChanged);
    connect(m_settings, &AppPreferences::sendKeyChanged, this, [this]() {
        m_composer->setCtrlEnterSends(m_settings->sendKey() == QLatin1String("ctrlEnter"));
        emit composerSendHintChanged();
    });
    connect(m_settings, &AppPreferences::showBusinessButtonChanged, this, [this]() {
        if (!m_settings->showBusinessButton()) m_ui->closeBusinessTools();
    });
    connect(m_settings, &AppPreferences::showKikiButtonChanged, this, [this]() {
        if (!m_settings->showKikiButton() && m_currentNavigationTab == QLatin1String("kiki")) setCurrentNavigationTab(QStringLiteral("messages"));
    });
    connect(m_settings, &AppPreferences::interfaceScaleChanged, this, [this]() {
        auto* theme = Platform::ThemeManager::s_instance;
        if (theme) theme->setInterfaceScalePercent(m_settings->interfaceScale());
        m_messageModel->setUiScale(theme ? theme->uiScale() : m_settings->interfaceScale() / 100.0);
    });
}

QString ZaloClient::currentConversationBackground() const {
    if (m_settings->chatBackgroundMode() == QLatin1String("avatar")) {
        if (!currentConversationIsGroup()) {
            const QString full = fullAvatarOf(m_currentConvId);
            if (!full.isEmpty()) return full;
        }
        return m_currentConvAvatar;
    }
    if (m_settings->chatBackgroundMode() == QLatin1String("custom") && !m_settings->chatBackgroundImage().isEmpty())
        return QUrl::fromLocalFile(m_settings->chatBackgroundImage()).toString();
    return QString();
}

QString ZaloClient::callBackgroundAvatar() const {
    if (m_settings->chatBackgroundMode() != QLatin1String("avatar") || !m_calls) return {};
    const QString avatar = m_calls->peerAvatar();
    if (avatar.isEmpty()) return {};
    const QString full = fullAvatarOf(m_calls->peerUid());
    return full.isEmpty() ? avatar : full;
}

QString ZaloClient::currentDeviceSummary() const {
    const QString os = QSysInfo::prettyProductName().trimmed();
    const QString host = QSysInfo::machineHostName().trimmed();
    if (!os.isEmpty() && !host.isEmpty()) return os + QStringLiteral(" · ") + host;
    if (!os.isEmpty()) return os;
    if (!host.isEmpty()) return host;
    return QStringLiteral("Linux");
}

QString ZaloClient::composerSendHint() const {
    if (m_settings->sendKey() == QLatin1String("ctrlEnter")) {
        return L("Nhấn Ctrl+Enter để gửi, Enter để xuống dòng", "Press Ctrl+Enter to send, Enter for new line");
    }
    return L("Nhấn Enter để gửi, Shift + Enter để xuống dòng", "Press Enter to send, Shift + Enter for new line");
}

void ZaloClient::showRendererFallbackNotice(const QString& kind) {
    showNotice(kind == QLatin1String("crash")
                   ? L("Lần trước Zalos gặp sự cố khi vẽ bằng card đồ họa nên đã chuyển về chế độ thường (không dùng GPU).",
                       "Zalos ran into a problem drawing with the graphics card last time, so it switched back to normal mode (no GPU).")
                   : L("Máy này không dùng được Vulkan nên Zalos đã chuyển về chế độ thường (không dùng GPU).",
                       "Vulkan is not available on this machine, so Zalos switched back to normal mode (no GPU)."));
}

void ZaloClient::restartApp() {
    emit restartRequested();
}

void ZaloClient::quitApp() {
    // finishActivity() ends the Android activity; QGuiApplication::quit() alone
    // does not end the Qt activity on Android.
#ifdef ZALOS_PLATFORM_ANDROID
    Platform::Android::finishActivity();
#endif
    QGuiApplication::quit();
}

QString ZaloClient::appVersion() const {
#ifdef ZALOS_APP_VERSION
    return QStringLiteral(ZALOS_APP_VERSION);
#else
    return QCoreApplication::applicationVersion();
#endif
}

QString ZaloClient::qtRuntimeVersion() const {
    return QString::fromLatin1(qVersion());
}

bool ZaloClient::multimediaAvailable() const {
    return Platform::MultimediaSupport::available();
}

QString ZaloClient::rendererBackend() const {
    switch (QQuickWindow::graphicsApi()) {
    case QSGRendererInterface::Vulkan:
        return QStringLiteral("Vulkan");
    case QSGRendererInterface::OpenGL:
        return QStringLiteral("OpenGL");
    case QSGRendererInterface::Software:
        return L("Phần mềm", "Software");
    default:
        return L("Mặc định", "Default");
    }
}

QString ZaloClient::platformName() const {
    return QGuiApplication::platformName();
}

bool ZaloClient::trayAvailable() const {
    if (m_trayAvailableOverride >= 0) return m_trayAvailableOverride != 0;
    const auto* tray = Platform::SystemTrayController::s_instance;
    return tray && tray->cachedAvailable();
}

}
