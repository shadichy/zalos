#include <functional>
#include <iostream>
#include <memory>

#include <QAbstractEventDispatcher>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QImageReader>
#include <QNetworkProxyFactory>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml/QQmlExtensionPlugin>

#include "app/app_bootstrap.h"
#include "core/base/memory_tuning.h"
#include "core/call/call_bridge.h"
#include "core/fs/file_utils.h"
#include "core/models/rich_composer.h"
#include "core/network/app_preferences.h"
#include "core/network/conversation_actions.h"
#include "core/network/deep_link.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "core/platform/android/android_bridge.h"
#include "core/platform/android/android_platform.h"
#endif
#include "core/network/guarded_network_access_manager.h"
#include "core/network/link_opener.h"
#include "core/network/message_removal.h"
#include "core/network/presence.h"
#include "core/network/update_controller.h"
#include "core/network/zalo_client.h"
#include "core/paint/scene_paint.h"
#include "core/paint/window_buffers.h"
#include "core/platform/app_lock.h"
#include "core/platform/avatar_image_provider.h"
#include "core/platform/icon_image_provider.h"
#include "core/platform/idle_trim.h"
#include "core/platform/input_activity.h"
#include "core/platform/middle_autoscroll.h"
#include "core/platform/os_runtime.h"
#include "core/platform/qr_image_provider.h"
#include "core/platform/render_profile.h"
#include "core/platform/screenshot_service.h"
#include "core/platform/single_instance.h"
#include "core/platform/storage_manager.h"
#include "core/platform/swipe_back.h"
#include "core/platform/system_tray.h"
#include "core/platform/theme_manager.h"
#include "core/platform/wheel_boost.h"
#include "core/platform/wheel_zoom.h"
#include "core/platform/window_frame.h"

Q_IMPORT_QML_PLUGIN(ZalosPlugin)

namespace {

constexpr int kQuitReplyWaitMs = 2000;
constexpr int kOwnStatusReplyWaitMs = 1000;

void wireTrayController(Zalos::Core::Platform::SystemTrayController* trayController,
                        Zalos::Core::Network::ZaloClient* zaloClient,
                        Zalos::Core::Platform::ThemeManager* themeManager) {
    auto* preferences = zaloClient->settings();
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::antiPeekingToggled,
                     preferences, &Zalos::Core::Network::AppPreferences::setAntiPeeking);
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::hideStrangersToggled,
                     preferences, &Zalos::Core::Network::AppPreferences::setHideStrangers);
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::notificationsToggled,
                     preferences, &Zalos::Core::Network::AppPreferences::setNotifyNewMessage);
    using Preferences = Zalos::Core::Network::AppPreferences;
    const auto applyTrayToggles = [preferences, trayController]() {
        trayController->setAntiPeeking(preferences->antiPeeking());
        trayController->setHideStrangers(preferences->hideStrangers());
        trayController->setNotificationsEnabled(preferences->notifyNewMessage());
    };
    for (const auto changed : {&Preferences::antiPeekingChanged, &Preferences::hideStrangersChanged, &Preferences::notifyNewMessageChanged})
        QObject::connect(preferences, changed, trayController, applyTrayToggles);
    applyTrayToggles();
    const auto applyTrayIconAppearance = [zaloClient, themeManager, trayController]() {
        trayController->setIconAppearance(zaloClient->settings()->trayMonochrome(), themeManager->isDarkMode());
    };
    QObject::connect(preferences, &Preferences::trayMonochromeChanged, trayController, applyTrayIconAppearance);
    QObject::connect(themeManager, &Zalos::Core::Platform::ThemeManager::darkModeChanged, trayController, applyTrayIconAppearance);
    applyTrayIconAppearance();
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::appLanguageChanged, trayController,
                     [zaloClient, trayController]() { trayController->setLanguage(zaloClient->appLanguage()); });
    trayController->setLanguage(zaloClient->appLanguage());

    QObject::connect(zaloClient->conversationModel(), &Zalos::Core::Models::ConversationModel::unreadCountChanged,
                     trayController, &Zalos::Core::Platform::SystemTrayController::setUnreadCount);
    trayController->setUnreadCount(zaloClient->conversationModel()->totalUnreadCount(),
                                   zaloClient->conversationModel()->hasAnyUnreadMention(),
                                   zaloClient->conversationModel()->allUnreadMuted());
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::markAllReadRequested,
                     zaloClient, [zaloClient]() {
        if (!zaloClient->isLoggedIn()) return;
        if (zaloClient->appLock() && zaloClient->appLock()->locked()) return;
        zaloClient->conversationActions()->markAllConversationsRead();
    });
    if (zaloClient->appLock()) {
        QObject::connect(zaloClient->appLock(), &Zalos::Core::Platform::AppLock::lockedChanged, trayController,
                         [zaloClient, trayController]() { trayController->setLocked(zaloClient->appLock()->locked()); });
        trayController->setLocked(zaloClient->appLock()->locked());
    }
    auto syncTrayOffline = [zaloClient, trayController]() {
        const bool paused = zaloClient->isLoggedIn() && zaloClient->connectionPaused();
        trayController->setPaused(paused);
        trayController->setOffline(zaloClient->isLoggedIn() && !zaloClient->isConnected() && !paused);
    };
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::connectionPausedChanged, trayController, syncTrayOffline);
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::connectionStateChanged, trayController, syncTrayOffline);
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::loginStateChanged, trayController, syncTrayOffline);
    syncTrayOffline();
}

void wireComposerColors(Zalos::Core::Network::ZaloClient* zaloClient, Zalos::Core::Platform::ThemeManager* themeManager) {
    const auto apply = [zaloClient, themeManager]() {
        zaloClient->composer()->setMentionColor(themeManager->uiLinkColor());
    };
    QObject::connect(themeManager, &Zalos::Core::Platform::ThemeManager::themeColorsChanged, zaloClient, apply);
    apply();
}

void forceQuitWindows(const QQmlApplicationEngine& engine) {
    for (QObject* obj : engine.rootObjects()) {
        if (obj) obj->setProperty("forceQuit", true);
    }
}

void endCalls(Zalos::Core::Network::ZaloClient* zaloClient) {
    if (!zaloClient->calls()) return;
    zaloClient->calls()->hangup();
    zaloClient->calls()->shutdown();
}

void wireRootObject(QObject* obj, Zalos::Core::Platform::SystemTrayController* trayController,
                    Zalos::Core::Network::ZaloClient* zaloClient, Zalos::Core::Platform::SingleInstance& singleInstance) {
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::toggleWindowRequested,
                     obj, [obj]() {
        QMetaObject::invokeMethod(obj, "toggleVisibility");
    });
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::openSettingsRequested,
                     obj, [obj, zaloClient]() {
        QMetaObject::invokeMethod(obj, "showAndActivate");
        zaloClient->openSettings(QStringLiteral("general"));
    });
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::quitRequested,
                     obj, [obj, zaloClient, trayController]() {
        obj->setProperty("forceQuit", true);
        endCalls(zaloClient);
        trayController->shutdown();
        QGuiApplication::quit();
    });
    auto activate = [obj](const QString& token) {
        if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
        QMetaObject::invokeMethod(obj, "showAndActivate");
    };
    QObject::connect(&singleInstance, &Zalos::Core::Platform::SingleInstance::activationRequested, obj, activate);
    QObject::connect(&singleInstance, &Zalos::Core::Platform::SingleInstance::openRequested, zaloClient,
                     [zaloClient](const QString& url) { zaloClient->links()->openDeepLink(url); });
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::windowActivationRequested, obj, activate);
}

QStringList restartArguments() {
    QStringList args;
    for (const QString& a : QCoreApplication::arguments().mid(1)) {
        if (a == QLatin1String("--hidden") || a == QLatin1String("--autostart")) continue;
        if (Zalos::Core::Network::DeepLink::isLaunchUrl(a)) continue;
        args << a;
    }
    return args;
}

void restartApplication(QQmlApplicationEngine& engine, Zalos::Core::Platform::SingleInstance& singleInstance,
                        const QProcessEnvironment& launchEnvironment, Zalos::Core::Network::ZaloClient* zaloClient,
                        Zalos::Core::Platform::SystemTrayController* trayController) {
    forceQuitWindows(engine);
    endCalls(zaloClient);
    trayController->shutdown();
    zaloClient->removal()->finishPending(kQuitReplyWaitMs);
    zaloClient->presence()->finishOwnStatus(kOwnStatusReplyWaitMs);
    const QString trustedAppImage = Zalos::Core::Fs::FileUtils::trustedAppImagePath();
    const QString exe = trustedAppImage.isEmpty() ? QCoreApplication::applicationFilePath() : trustedAppImage;
    singleInstance.release();
    QProcess relaunch;
    relaunch.setProgram(exe);
    relaunch.setArguments(restartArguments());
    relaunch.setProcessEnvironment(launchEnvironment);
    relaunch.startDetached();
    QCoreApplication::exit(0);
}

class ExposeWatcher : public QObject {
public:
    ExposeWatcher(QWindow* window, std::function<void()> onChange)
        : QObject(window), m_onChange(std::move(onChange)) {
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Expose) QTimer::singleShot(0, this, m_onChange);
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_onChange;
};

bool callInProgress(Zalos::Core::Network::ZaloClient* zaloClient) {
    auto* calls = zaloClient->calls();
    return calls && !calls->phase().isEmpty() && calls->phase() != QLatin1String("ended");
}

void installIdleHeapDecay(Zalos::Core::Network::ZaloClient* zaloClient) {
    auto* dispatcher = QCoreApplication::eventDispatcher();
    if (!dispatcher) return;
    auto idleClock = std::make_shared<QElapsedTimer>();
    idleClock->start();
    QObject::connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock, zaloClient, [idleClock, zaloClient]() {
        if (idleClock->elapsed() < 10000) return;
        if (callInProgress(zaloClient)) return;
        idleClock->restart();
        Zalos::Core::decayProcessHeap();
    });
}

void setupWindowLifecycle(QQuickWindow* window, QQmlApplicationEngine& engine, Zalos::Core::Network::ZaloClient* zaloClient,
                          const Zalos::Core::Platform::RenderProfile& renderProfile, const QElapsedTimer& startupClock,
                          const std::function<void()>& performRestart) {
    auto attemptMarked = std::make_shared<bool>(false);
    auto firstFrameSwapped = std::make_shared<bool>(false);
    if (renderProfile.backend != Zalos::Core::Platform::RenderProfile::Backend::Software) {
        window->setPersistentGraphics(false);
        window->setPersistentSceneGraph(false);
    }
    const auto isWindowInactive = [window]() {
        return !window->isVisible() || window->visibility() == QWindow::Minimized || !window->isExposed();
    };
    if (window->isVisible() && renderProfile.guarded()) {
        *attemptMarked = true;
        Zalos::Core::Platform::RenderGuard::markAttempt(renderProfile.backend);
    }
    QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window,
                     []() { Zalos::Core::Platform::RenderGuard::setRenderThread(); }, Qt::DirectConnection);
    auto firstFrame = std::make_shared<QMetaObject::Connection>();
    *firstFrame = QObject::connect(window, &QQuickWindow::frameSwapped, window, [firstFrame, firstFrameSwapped, window, startupClock]() {
        *firstFrameSwapped = true;
        Zalos::Core::Platform::RenderGuard::markFirstFrame();
        QObject::disconnect(*firstFrame);
        const auto api = window->rendererInterface() ? window->rendererInterface()->graphicsApi()
                                                     : QSGRendererInterface::Unknown;
        const char* name = api == QSGRendererInterface::Vulkan ? "vulkan"
                         : api == QSGRendererInterface::OpenGL ? "opengl"
                         : api == QSGRendererInterface::Software ? "software" : "other";
        std::cerr << "[zalos] renderer active: " << name << " (first frame " << startupClock.elapsed() << " ms)" << std::endl;
    });
    auto* bgTrimTimer = new QTimer(window);
    bgTrimTimer->setSingleShot(true);
    bgTrimTimer->setInterval(15000);
    QObject::connect(bgTrimTimer, &QTimer::timeout, window, [window, &engine, zaloClient, isWindowInactive]() {
        if (!isWindowInactive() || callInProgress(zaloClient)) return;
        zaloClient->trimMemoryForBackground();
        Zalos::Core::Paint::ScenePaint::clearCaches();
        engine.trimComponentCache();
        engine.collectGarbage();
        if (!window->isVisible()) {
            window->releaseResources();
            Zalos::Core::Paint::releaseWindowBuffers(window);
        }
        Zalos::App::Bootstrap::markColdAnonymousMappings();
        if (const QString usage = Zalos::Core::allocatorUsage(); !usage.isEmpty()) {
            std::cerr << "[zalos] heap after background trim: " << usage.toStdString() << std::endl;
        }
    });
    zaloClient->setWindowVisible(window->isVisible());
    const auto updateViewing = [window, zaloClient, bgTrimTimer, isWindowInactive]() {
        Zalos::Core::Paint::noteWindowDecoration(window);
        zaloClient->setWindowViewing(window->isVisible() && window->isActive()
                                     && window->visibility() != QWindow::Minimized);
        if (isWindowInactive()) bgTrimTimer->start();
        else bgTrimTimer->stop();
    };
    updateViewing();
    QObject::connect(window, &QWindow::activeChanged, zaloClient, updateViewing);
    QObject::connect(window, &QWindow::visibilityChanged, zaloClient, updateViewing);
    new ExposeWatcher(window, updateViewing);
    QObject::connect(window, &QWindow::visibleChanged, bgTrimTimer,
                     [bgTrimTimer, zaloClient, attemptMarked, firstFrameSwapped, renderProfile, isWindowInactive](bool visible) {
        if (visible && !*attemptMarked && !*firstFrameSwapped && renderProfile.guarded()) {
            *attemptMarked = true;
            Zalos::Core::Platform::RenderGuard::markAttempt(renderProfile.backend);
        }
        zaloClient->setWindowVisible(visible);
        if (isWindowInactive()) bgTrimTimer->start();
        else bgTrimTimer->stop();
    });
    if (!window->isVisible()) bgTrimTimer->start();
    QObject::connect(window, &QQuickWindow::sceneGraphError, window,
                     [renderProfile, performRestart](QQuickWindow::SceneGraphError, const QString& message) {
        std::cerr << "[zalos] scene graph error: " << message.toStdString() << std::endl;
        if (!renderProfile.guarded()) return;
        Zalos::Core::Platform::RenderGuard::recordFailure(renderProfile.backend);
        performRestart();
    });
}

void addQmlSources(QQmlApplicationEngine& engine) {
    engine.addImageProvider("avatar", new Zalos::Core::Platform::AvatarImageProvider);
    engine.addImageProvider("cover", new Zalos::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("media", new Zalos::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("icon", new Zalos::Core::Platform::IconImageProvider);
    engine.addImageProvider("qr", new Zalos::Core::Platform::QrImageProvider);
    engine.addImageProvider("screenshot", new Zalos::Core::Platform::ScreenshotPreviewProvider);
    engine.addImportPath("qrc:/");
    engine.addImportPath("qrc:/qt/qml");
}

void syncUiScale(Zalos::Core::Network::ZaloClient* zaloClient, Zalos::Core::Platform::ThemeManager* themeManager) {
    themeManager->setInterfaceScalePercent(zaloClient->settings()->interfaceScale());
    zaloClient->messageModel()->setUiScale(themeManager->uiScale());
    QObject::connect(themeManager, &Zalos::Core::Platform::ThemeManager::uiScaleChanged, zaloClient,
                     [zaloClient, themeManager]() {
        zaloClient->messageModel()->setUiScale(themeManager->uiScale());
    });
}

void openInitialTab(Zalos::Core::Network::ZaloClient* zaloClient, const QString& tab) {
    zaloClient->setCurrentNavigationTab(tab);
    if (tab == "contacts") zaloClient->contactModel()->setCategoryFilter("friends");
}

void scheduleScreenshot(QCoreApplication& app, const QQmlApplicationEngine& engine,
                        const Zalos::App::Bootstrap::LaunchOptions& options) {
    QTimer::singleShot(options.screenshotDelayMs, &app, [&engine, path = *options.screenshotPath]() {
        for (QObject* obj : engine.rootObjects()) {
            if (auto* window = qobject_cast<QQuickWindow*>(obj)) window->grabWindow().save(path);
        }
        QGuiApplication::quit();
    });
}

}

int main(int argc, char* argv[]) {
    using namespace Zalos::App::Bootstrap;
    Zalos::Core::configureAllocator();
    Zalos::Core::Fs::FileUtils::hideInheritedFilesFromChildren();
    QElapsedTimer startupClock;
    startupClock.start();
    const QProcessEnvironment launchEnvironment = QProcessEnvironment::systemEnvironment();
    Zalos::Core::Platform::OsRuntime::configureUmask();
    Zalos::Core::Platform::OsRuntime::initProcessLimits();

    configureBundledQtEnv();
    keepPrecompiledQml();
    QCoreApplication::setOrganizationName("Zalos");
    QCoreApplication::setApplicationName("Zalos");
    migrateLegacySettings();
    if (qEnvironmentVariableIsSet("ZALOS_OWN_SCALE_FACTOR")) {
        qunsetenv("QT_SCALE_FACTOR");
        qunsetenv("ZALOS_OWN_SCALE_FACTOR");
    }
    if (const std::optional<int> exitCode = runCommandLineTool(argc, argv)) return *exitCode;
    if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION")) {
        qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "5000");
    }
    Zalos::Core::configureJsHeapLimit();
    if (!staysOnTerminal(argc, argv)) sendOutputToLogFile();

    if (qEnvironmentVariableIsEmpty("QT_MESSAGE_PATTERN")) {
        qputenv("QT_MESSAGE_PATTERN", "[%{time hh:mm:ss.zzz}] %{if-category}%{category}: %{endif}%{message}");
    }

    Zalos::Core::Platform::WindowFrame::applyPlatform();

    const Zalos::Core::Platform::RenderProfile renderProfile = chooseRenderer();

    configureInputMethod();
    setupMinimalPluginPath();

    QGuiApplication app(argc, argv);
    QNetworkProxyFactory::setUseSystemConfiguration(true);
    QImageReader::setAllocationLimit(64);
    describeApplication(app);
    Zalos::Core::Platform::WheelBoost::applyWheelScrollLines(app.styleHints());
    Zalos::Core::Platform::WheelBoost wheelBoost;
    Zalos::Core::Platform::MiddleAutoScroll middleAutoScroll;
    Zalos::Core::Platform::InputActivity inputActivity;
    Zalos::Core::Platform::SwipeBack swipeBack;
    Zalos::Core::Platform::WheelZoom wheelZoom;

    const LaunchOptions options = readLaunchOptions(app);
    if (options.testGui) QTimer::singleShot(1000, &app, &QGuiApplication::quit);

    Zalos::Core::Platform::SingleInstance singleInstance(Zalos::Core::Platform::SingleInstance::defaultId());
    if (!options.diagnostic() && qEnvironmentVariable("ZALOS_ALLOW_MULTIPLE") != QLatin1String("1")
        && !singleInstance.start(options.urls)) {
        std::cout << "Zalos đang chạy: đã chuyển tới cửa sổ hiện có." << std::endl;
        return 0;
    }

    Zalos::Core::Platform::ThemeManager::registerEmojiFallbackFont();
    auto themeManager = new Zalos::Core::Platform::ThemeManager(&app);
    const auto zaloClientOwner = std::make_unique<Zalos::Core::Network::ZaloClient>();
    auto* zaloClient = zaloClientOwner.get();
    QObject::connect(&inputActivity, &Zalos::Core::Platform::InputActivity::activity, zaloClient,
                     &Zalos::Core::Network::ZaloClient::userInputReceived);
    syncUiScale(zaloClient, themeManager);
    auto trayController = new Zalos::Core::Platform::SystemTrayController(&app);
    const bool wantsHiddenLaunch = options.startHidden
                                   || (options.autostarted && zaloClient->settings()->startHiddenInTray());
    if (wantsHiddenLaunch) trayController->seedAvailabilitySync();
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::availabilityChanged, zaloClient,
                     &Zalos::Core::Network::ZaloClient::trayAvailableChanged);
    zaloClient->setLaunchHidden(wantsHiddenLaunch && zaloClient->trayAvailable());
    zaloClient->storage()->setAvatarMemoryCleaner([]() { Zalos::Core::Platform::AvatarImageProvider::clearMemCache(); });

    wireTrayController(trayController, zaloClient, themeManager);
    wireComposerColors(zaloClient, themeManager);

    if (options.tab) openInitialTab(zaloClient, *options.tab);
    if (qEnvironmentVariable("ZALOS_TEXT_RENDERING").toLower() != "qt") {
        QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    }

#ifdef ZALOS_PLATFORM_ANDROID
    // Registers the Java->C++ callbacks (file picks, notification actions)
    // before any engine singleton can trigger them.
    Zalos::Core::Platform::Android::initBridge();
    // Ask once up front (standard mobile pattern): mic+camera for calls,
    // notifications for messages. Delayed so the activity is fully resumed —
    // requestPermissions from a not-yet-resumed activity is a silent no-op.
    QTimer::singleShot(3000, []() {
        Zalos::Core::Platform::Android::requestMicPermission();
        Zalos::Core::Platform::Android::requestNotificationPermission();
    });
#endif
    Zalos::Core::Network::GuardedNetworkAccessManagerFactory guardedNetworkFactory;
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&guardedNetworkFactory);
    addQmlSources(engine);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [trayController, zaloClient, &singleInstance](QObject* obj, const QUrl& objUrl) {
        if (!obj) {
            std::cerr << "Failed to load QML root component: " << objUrl.toString().toStdString() << std::endl;
            QCoreApplication::exit(-1);
            return;
        }
        wireRootObject(obj, trayController, zaloClient, singleInstance);
    }, Qt::QueuedConnection);

    engine.loadFromModule("Zalos", "Main");

#ifdef ZALOS_PLATFORM_ANDROID
    // Android back button/gesture: items may consume Key_Back before the window
    // ever gets a close event, so intercept at application level and route to
    // the QML back handler. Returning false lets the app exit normally.
    class BackInterceptor : public QObject {
    public:
        BackInterceptor(QWindow* window, QObject* root, QObject* parent)
            : QObject(parent), m_window(window), m_root(root) {}
        bool eventFilter(QObject* obj, QEvent* ev) override {
            if (ev->type() != QEvent::KeyPress && ev->type() != QEvent::KeyRelease) return false;
            // Key events are delivered to the focus object (e.g. the composer's
            // TextInput), not the window; resolve the owning window either way.
            QWindow* target = qobject_cast<QWindow*>(obj);
            if (!target) {
                if (const auto* item = qobject_cast<QQuickItem*>(obj)) target = item->window();
            }
            if (!target || target != m_window) return QObject::eventFilter(obj, ev);
            const auto* ke = static_cast<QKeyEvent*>(ev);
            // Android synthesizes Escape when a touch is cancelled (keyboard
            // opening, edge gestures); swallow it so QML back handlers do not
            // treat a plain tap as "go back".
            if (ke->key() == Qt::Key_Escape) {
                ev->accept();
                return true;
            }
            // Only Key_Back is the Android back key.
            if (ke->key() != Qt::Key_Back) return false;
            if (ev->type() == QEvent::KeyRelease || ke->isAutoRepeat()) return true; // never leak the release
            // Android 16 predictive back and the legacy path can both dispatch
            // the same press within a millisecond; treat that as one press.
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - m_lastHandled < 250) return true;
            m_lastHandled = now;
            bool consumed = false;
            QMetaObject::invokeMethod(m_root, "mobileGoBack", Q_RETURN_ARG(bool, consumed));
            if (!consumed) {
                // Nothing left to pop: an unhandled back neither closes the
                // window nor finishes the Qt activity on Android.
                Zalos::Core::Platform::Android::finishActivity();
            }
            return true;
        }
    private:
        QWindow* m_window;
        QObject* m_root;
        qint64 m_lastHandled{0};
    };
    for (QObject* obj : engine.rootObjects()) {
        if (auto* window = qobject_cast<QQuickWindow*>(obj))
            app.installEventFilter(new BackInterceptor(window, obj, &app));
    }
#endif

    for (const QString& url : options.urls) zaloClient->links()->openDeepLink(url);

    installGracefulQuitOnTerm(app, [&engine, zaloClient, trayController]() {
        forceQuitWindows(engine);
        endCalls(zaloClient);
        trayController->shutdown();
        QGuiApplication::quit();
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, zaloClient, [zaloClient, trayController]() {
        Zalos::Core::Platform::RenderGuard::markFirstFrame();
        if (zaloClient->calls()) zaloClient->calls()->shutdown();
        trayController->shutdown();
        zaloClient->removal()->finishPending(kQuitReplyWaitMs);
        zaloClient->presence()->finishOwnStatus(kOwnStatusReplyWaitMs);
    });

    auto restarting = std::make_shared<bool>(false);
    auto performRestart = [&engine, &singleInstance, &launchEnvironment, zaloClient, trayController, restarting]() {
        if (*restarting) return;
        *restarting = true;
        restartApplication(engine, singleInstance, launchEnvironment, zaloClient, trayController);
    };
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::restartRequested, &app, performRestart);
    zaloClient->updates()->startUpdateSchedule();
    QObject::connect(&swipeBack, &Zalos::Core::Platform::SwipeBack::swipeBack, zaloClient,
                     &Zalos::Core::Network::ZaloClient::swipeBackRequested);
    QObject::connect(&wheelZoom, &Zalos::Core::Platform::WheelZoom::zoomStep, zaloClient,
                     &Zalos::Core::Network::ZaloClient::interfaceZoomRequested);

    for (QObject* obj : engine.rootObjects()) {
        auto* window = qobject_cast<QQuickWindow*>(obj);
        if (!window) continue;
        window->installEventFilter(&wheelBoost);
        window->installEventFilter(&middleAutoScroll);
        window->installEventFilter(&inputActivity);
        window->installEventFilter(&swipeBack);
        window->installEventFilter(&wheelZoom);
        setupWindowLifecycle(window, engine, zaloClient, renderProfile, startupClock, performRestart);
    }
    installIdleHeapDecay(zaloClient);
    const auto releaseBuffers = [&engine]() {
        for (QObject* obj : engine.rootObjects()) {
            Zalos::Core::Paint::releaseWindowBuffersWhenStill(qobject_cast<QQuickWindow*>(obj));
        }
    };
    Zalos::Core::Platform::IdleTrim idleTrim({
        .busy = [zaloClient]() { return callInProgress(zaloClient); },
        .light = [zaloClient, &engine, releaseBuffers]() {
            if (auto* store = zaloClient->offlineStore()) store->shrinkMemory();
            engine.collectGarbage();
            releaseBuffers();
        },
        .deep = [zaloClient, releaseBuffers]() {
            Zalos::Core::Platform::AvatarImageProvider::releaseDecodedImages();
            zaloClient->trimIdleCaches();
            releaseBuffers();
        },
    });
    QObject::connect(&inputActivity, &Zalos::Core::Platform::InputActivity::used, &idleTrim,
                     &Zalos::Core::Platform::IdleTrim::noteInput);
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::memoryTrimRequested, &engine, [&engine]() {
        engine.collectGarbage();
        engine.trimComponentCache();
    });

    const QString vulkanNotice = Zalos::Core::Platform::RenderGuard::takeVulkanNotice();
    if (!vulkanNotice.isEmpty()) {
        QTimer::singleShot(2000, zaloClient, [zaloClient, vulkanNotice]() { zaloClient->showRendererFallbackNotice(vulkanNotice); });
    }

    if (options.screenshotPath) scheduleScreenshot(app, engine, options);
    if (!options.diagnostic()) scheduleLeftoverMountSweep(app);

    return app.exec();
}
