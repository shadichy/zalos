#include <optional>
#include <QGuiApplication>
#include <QSettings>
#include <QImageReader>
#include <QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QQmlContext>
#include <QIcon>
#include <QProcessEnvironment>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QPixmapCache>
#include <QQuickWindow>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QSet>
#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "core/network/zalo_client.h"
#include "core/fs/file_utils.h"
#include "core/platform/theme_manager.h"
#include "core/platform/system_tray.h"
#include "core/crypto/db_cross.h"
#include "core/platform/avatar_image_provider.h"
#include "core/network/guarded_network_access_manager.h"
#include "core/platform/icon_image_provider.h"
#include "core/platform/qr_image_provider.h"
#include "core/platform/render_profile.h"
#include "core/platform/vulkan_probe.h"
#include "core/platform/window_frame.h"
#include "core/platform/wheel_boost.h"
#include "core/platform/swipe_back.h"
#include "core/platform/wheel_zoom.h"
#include "core/platform/middle_autoscroll.h"
#include "core/platform/input_activity.h"
#include "core/platform/app_lock.h"
#include "core/platform/dependency_report.h"
#include "core/platform/single_instance.h"
#include "core/network/deep_link.h"
#ifdef ZALOS_PLATFORM_ANDROID
#include "core/platform/android/android_bridge.h"
#include "core/platform/android/android_platform.h"
#endif

Q_IMPORT_QML_PLUGIN(ZalosPlugin)

#ifdef __GLIBC__
#include <malloc.h>
#endif
#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#endif

namespace {

void scanRunningInputMethods(bool& fcitxRunning, bool& ibusRunning) {
#ifdef __linux__
    DIR* dir = ::opendir("/proc");
    if (!dir) return;
    char path[64];
    char buf[64];
    while (const struct dirent* ent = ::readdir(dir)) {
        const char* name = ent->d_name;
        if (name[0] < '0' || name[0] > '9') continue;
        bool numeric = true;
        size_t len = 0;
        for (; name[len] != '\0'; ++len) {
            if (name[len] < '0' || name[len] > '9') {
                numeric = false;
                break;
            }
        }
        if (!numeric || len == 0 || len + 12 >= sizeof(path)) continue;
        std::memcpy(path, "/proc/", 6);
        std::memcpy(path + 6, name, len);
        std::memcpy(path + 6 + len, "/comm", 6);
        const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        ::close(fd);
        if (n <= 0) continue;
        ssize_t end = n;
        while (end > 0 && (buf[end - 1] == '\n' || buf[end - 1] == '\r' || buf[end - 1] == ' ' || buf[end - 1] == '\t')) {
            --end;
        }
        const std::string_view comm(buf, static_cast<size_t>(end));
        if (comm == "fcitx5" || comm == "fcitx") fcitxRunning = true;
        else if (comm == "ibus-daemon") ibusRunning = true;
        if (fcitxRunning && ibusRunning) break;
    }
    ::closedir(dir);
#else
    Q_UNUSED(fcitxRunning);
    Q_UNUSED(ibusRunning);
#endif
}

bool hasInputContextPlugin(const QString& key) {
    QStringList dirs;
    dirs << QLibraryInfo::path(QLibraryInfo::PluginsPath);
    const QString extra = qEnvironmentVariable("QT_PLUGIN_PATH");
    if (!extra.isEmpty()) {
        dirs << extra.split(QDir::listSeparator(), Qt::SkipEmptyParts);
    }
    for (const QString& dir : dirs) {
        const QDir icDir(dir + "/platforminputcontexts");
        if (!icDir.entryList({"*" + key + "*platforminputcontext*"}, QDir::Files).isEmpty()) {
            return true;
        }
    }
    return false;
}

const QByteArray& sessionBusOwnedNames() {
    static const QByteArray names = [] {
        QProcess proc;
        proc.setProcessEnvironment(Zalos::Core::Fs::FileUtils::launchEnvironment(QProcessEnvironment::systemEnvironment()));
        proc.start("dbus-send", {"--session", "--print-reply", "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus",
                                 "org.freedesktop.DBus.ListNames"});
        if (!proc.waitForFinished(1500) || proc.exitCode() != 0) return QByteArray{};
        return proc.readAllStandardOutput();
    }();
    return names;
}

bool sessionBusHasName(const QString& name) {
    const QByteArray& reply = sessionBusOwnedNames();
    if (reply.isEmpty()) return false;
    return reply.contains('"' + name.toUtf8() + '"');
}

void configureInputMethod() {
    const QString forced = qEnvironmentVariable("ZALOS_IM_MODULE");
    if (!forced.isEmpty()) {
        if (forced == "native" || forced == "none") {
            qunsetenv("QT_IM_MODULE");
        } else {
            qputenv("QT_IM_MODULE", forced.toUtf8());
        }
        return;
    }

    const QString current = qEnvironmentVariable("QT_IM_MODULE").toLower();
    if (!current.isEmpty() && current != "ibus" && current != "fcitx" && current != "fcitx5" && current != "wayland") return;
    const bool hasFcitxPlugin = hasInputContextPlugin("fcitx");
    const bool hasIbusPlugin = hasInputContextPlugin("ibus");
    bool procFcitx = false;
    bool procIbus = false;
    scanRunningInputMethods(procFcitx, procIbus);
    std::optional<bool> fcitxKnown;
    std::optional<bool> ibusKnown;
    const auto fcitxRunning = [&]() {
        if (!fcitxKnown)
            fcitxKnown = procFcitx || sessionBusHasName("org.fcitx.Fcitx5") || sessionBusHasName("org.freedesktop.portal.Fcitx");
        return *fcitxKnown;
    };
    const auto ibusRunning = [&]() {
        if (!ibusKnown)
            ibusKnown = procIbus || sessionBusHasName("org.freedesktop.IBus") || sessionBusHasName("org.freedesktop.portal.IBus");
        return *ibusKnown;
    };

    if ((current == "ibus" && hasIbusPlugin && ibusRunning())
        || ((current == "fcitx" || current == "fcitx5") && hasFcitxPlugin && fcitxRunning())) {
        return;
    }

    QString chosen;
    if (hasFcitxPlugin && fcitxRunning()) {
        chosen = "fcitx";
    } else if (hasIbusPlugin && (ibusRunning() || fcitxRunning())) {
        chosen = "ibus";
    }

    if (chosen.isEmpty()) {
        if (!current.isEmpty() && current != "wayland") qunsetenv("QT_IM_MODULE");
        return;
    }

    qputenv("QT_IM_MODULE", chosen.toUtf8());
    qputenv("XMODIFIERS", QByteArray("@im=") + (fcitxRunning() ? "fcitx" : "ibus"));
    if (chosen == "ibus" && fcitxRunning() && (!ibusRunning() || sessionBusHasName("org.freedesktop.portal.IBus"))) {
        qputenv("IBUS_USE_PORTAL", "1");
    }
    if (QFile::exists("/.flatpak-info") || QFile::exists("/run/.containerenv") || QFile::exists("/.dockerenv")) {
        qputenv("IBUS_USE_PORTAL", "1");
    }
}

void ensureSymlink(const QString& target, const QString& linkPath) {
    const QFileInfo info(linkPath);
    if (info.isSymLink()) {
        if (QFileInfo::exists(info.symLinkTarget())) return;
        QFile::remove(linkPath);
    } else if (info.exists()) {
        return;
    }
    QFile::link(target, linkPath);
}

void setupMinimalPluginPath() {
    if (qEnvironmentVariableIsSet("ZALOS_BUNDLED_QT")) {
        const QString bundledPlugins = qEnvironmentVariable("QT_PLUGIN_PATH");
        if (!bundledPlugins.isEmpty()) {
            QCoreApplication::setLibraryPaths(bundledPlugins.split(QDir::listSeparator(), Qt::SkipEmptyParts));
        }
        return;
    }

    QStringList srcDirs;
    const QString systemPlugins = QLibraryInfo::path(QLibraryInfo::PluginsPath);
    if (!systemPlugins.isEmpty() && QFileInfo::exists(systemPlugins)) {
        srcDirs << systemPlugins;
    }
    const QString extraPlugins = qEnvironmentVariable("QT_PLUGIN_PATH");
    if (!extraPlugins.isEmpty()) {
        for (const QString& dir : extraPlugins.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
            if (QFileInfo::exists(dir) && !srcDirs.contains(dir)) srcDirs << dir;
        }
    }
    if (srcDirs.isEmpty()) return;

    QString runtimeBase = qEnvironmentVariable("XDG_RUNTIME_DIR");
    bool usingTempFallback = false;
    if (runtimeBase.isEmpty() || !QFileInfo::exists(runtimeBase)) {
        runtimeBase = QDir::tempPath();
        usingTempFallback = true;
    }
#ifdef __linux__
    const quint64 selfUid = quint64(::getuid());
    const QString uidStr = QString::number(selfUid);
#else
    const QString uidStr = QStringLiteral("0");
#endif
    const QString runtimeDir = runtimeBase + QStringLiteral("/zalos-qt-plugins-%1-%2")
                                                 .arg(uidStr, QString::fromLatin1(qVersion()));
    QDir root(runtimeDir);
    if (!root.exists() && !root.mkpath(QStringLiteral("."))) return;
    if (usingTempFallback) {
#ifdef __linux__
        const QFileInfo rtInfo(runtimeDir);
        if (!rtInfo.isDir() || rtInfo.isSymLink() || quint64(rtInfo.ownerId()) != selfUid) return;
#endif
        QFile::setPermissions(runtimeDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }

    const QSet<QString> allowedImagePlugins{
        QStringLiteral("libqjpeg.so"),
        QStringLiteral("libqgif.so"),
        QStringLiteral("libqwebp.so"),
        QStringLiteral("libqsvg.so"),
        QStringLiteral("libqico.so"),
        QStringLiteral("kimg_jxl.so"),
        QStringLiteral("libqjxl.so")
    };

    auto syncFilteredDir = [&](const QString& subName, const QSet<QString>& allowed) {
        QDir subDir(runtimeDir + QLatin1Char('/') + subName);
        if (!subDir.exists() && !subDir.mkpath(QStringLiteral("."))) return;
        for (const QFileInfo& entry : subDir.entryInfoList(QDir::Files | QDir::System | QDir::NoDotAndDotDot)) {
            if (!allowed.contains(entry.fileName()) || (entry.isSymLink() && !QFileInfo::exists(entry.symLinkTarget()))) {
                QFile::remove(entry.absoluteFilePath());
            }
        }
        for (const QString& base : srcDirs) {
            const QDir srcSub(base + QLatin1Char('/') + subName);
            if (!srcSub.exists()) continue;
            for (const QFileInfo& f : srcSub.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
                if (allowed.contains(f.fileName())) {
                    ensureSymlink(f.absoluteFilePath(), subDir.filePath(f.fileName()));
                }
            }
        }
    };

    syncFilteredDir(QStringLiteral("imageformats"), allowedImagePlugins);

    for (const QFileInfo& entry : root.entryInfoList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot)) {
        if (entry.isSymLink() && !QFileInfo::exists(entry.symLinkTarget())) {
            QFile::remove(entry.absoluteFilePath());
        }
    }

    for (const QString& base : srcDirs) {
        const QDir src(base);
        for (const QFileInfo& sub : src.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = sub.fileName();
            if (name == QLatin1String("styles") || name == QLatin1String("imageformats")
                || name == QLatin1String("platformthemes")) {
                continue;
            }
            ensureSymlink(sub.absoluteFilePath(), root.filePath(name));
        }
    }

    qputenv("QT_PLUGIN_PATH", runtimeDir.toUtf8());
    QCoreApplication::setLibraryPaths({runtimeDir});
}

void markColdAnonymousMappings() {
#ifdef __linux__
    constexpr int kMadvCold = 20;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        const size_t sp1 = line.find(' ');
        if (sp1 == std::string::npos) continue;
        const size_t sp2 = line.find(' ', sp1 + 1);
        if (sp2 == std::string::npos) continue;
        if (sp2 - sp1 - 1 != 4 || line.compare(sp1 + 1, 4, "rw-p") != 0) continue;

        const size_t dash = line.find('-');
        if (dash == std::string::npos || dash >= sp1) continue;

        size_t pos = sp2 + 1;
        for (int field = 0; field < 3 && pos != std::string::npos; ++field) {
            while (pos < line.size() && line[pos] == ' ') ++pos;
            if (field == 2) break;
            pos = line.find(' ', pos);
        }
        if (pos == std::string::npos) continue;
        if (line[pos] != '0' || (pos + 1 < line.size() && line[pos + 1] != ' ')) continue;
        pos = line.find_first_not_of(' ', pos + 1);
        const std::string path = (pos != std::string::npos) ? line.substr(pos) : std::string();
        if (!path.empty() && path != "[heap]") continue;

        unsigned long start = 0;
        unsigned long end = 0;
        try {
            start = std::stoul(line.substr(0, dash), nullptr, 16);
            end = std::stoul(line.substr(dash + 1, sp1 - dash - 1), nullptr, 16);
        } catch (...) {
            continue;
        }
        if (end > start && end - start >= 65536UL) {
            ::madvise(reinterpret_cast<void*>(start), size_t(end - start), kMadvCold);
        }
    }
#endif
}

}

void configureBundledQtEnv() {
    const QString exeDir = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalPath();
    if (exeDir.isEmpty()) return;
    const QStringList candidates{
        QDir::cleanPath(exeDir + QStringLiteral("/../lib/zalos/qt6")),
        QDir::cleanPath(exeDir + QStringLiteral("/../lib64/zalos/qt6")),
        QDir::cleanPath(exeDir + QStringLiteral("/../lib/qt6-fallback")),
    };
    for (const QString& cand : candidates) {
        if (!QFileInfo::exists(cand + QStringLiteral("/plugins/platforms"))) continue;
        qputenv("ZALOS_BUNDLED_QT", "1");
        qputenv("QT_PLUGIN_PATH", (cand + QStringLiteral("/plugins")).toUtf8());
        const QString qmlDir = cand + QStringLiteral("/qml");
        qputenv("QML_IMPORT_PATH", qmlDir.toUtf8());
        qputenv("QML2_IMPORT_PATH", qmlDir.toUtf8());
        QCoreApplication::setLibraryPaths({cand + QStringLiteral("/plugins")});
        return;
    }
}

namespace {

void keepPrecompiledQml() {
#ifdef ZALOS_QML_SOURCES_DISCARDED
    qunsetenv("QML_DISABLE_DISK_CACHE");
    if (!qEnvironmentVariableIsSet("QML_DISK_CACHE")) return;
    QByteArray options = qgetenv("QML_DISK_CACHE");
    if (options.split(',').contains(QByteArrayLiteral("aot"))) return;
    if (!options.isEmpty()) options.append(',');
    qputenv("QML_DISK_CACHE", options.append("aot"));
#endif
}

void migrateLegacySettings() {
    QSettings current;
    if (current.value(QStringLiteral("migration/fromZalosApp")).toBool()) return;
    QSettings legacy(QStringLiteral("Zalos"), QStringLiteral("ZalosApp"));
    for (const QString& key : legacy.allKeys()) {
        if (!current.contains(key)) current.setValue(key, legacy.value(key));
    }
    current.setValue(QStringLiteral("migration/fromZalosApp"), true);
}

}

int main(int argc, char* argv[]) {
    QElapsedTimer startupClock;
    startupClock.start();
    const QProcessEnvironment launchEnvironment = QProcessEnvironment::systemEnvironment();
    ::umask(077);
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
    mallopt(M_MMAP_THRESHOLD, 256 * 1024);
    mallopt(M_TRIM_THRESHOLD, 512 * 1024);
#endif
#ifdef __linux__
    constexpr int kPrSetMemoryMerge = 67;
    ::prctl(kPrSetMemoryMerge, 1, 0, 0, 0);
#endif

    configureBundledQtEnv();
    keepPrecompiledQml();
    QCoreApplication::setOrganizationName("Zalos");
    QCoreApplication::setApplicationName("Zalos");
    migrateLegacySettings();
    if (qEnvironmentVariableIsSet("ZALOS_OWN_SCALE_FACTOR")) {
        qunsetenv("QT_SCALE_FACTOR");
        qunsetenv("ZALOS_OWN_SCALE_FACTOR");
    }
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) != "--check-deps") continue;
        if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
        QGuiApplication probe(argc, argv);
        return Zalos::Core::Platform::DependencyReport::run();
    }
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) != "--probe-vulkan") continue;
        return Zalos::Core::Platform::VulkanProbe::runCli(i + 1 < argc ? argv[i + 1] : "");
    }
    if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION")) {
        qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "5000");
    }
    bool foregroundRun = qEnvironmentVariableIsSet("ZALOS_DEBUG");
    for (int i = 1; i < argc && !foregroundRun; ++i) {
        const QByteArray a(argv[i]);
        foregroundRun = a == "--debug" || a == "--test-gui" || a.startsWith("--screenshot")
                        || a == "-h" || a == "--help" || a == "--version" || a == "-v";
    }
    if (!foregroundRun) {
        const QString logDir = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("logs");
        QDir().mkpath(logDir);
        const QString logFile = QDir(logDir).filePath("zalos.log");
        if (QFileInfo(logFile).size() > 2 * 1024 * 1024) {
            const QString backup = logFile + QStringLiteral(".1");
            QFile::remove(backup);
            QFile::rename(logFile, backup);
        }
        const QByteArray logPath = logFile.toLocal8Bit();
        if (std::freopen(logPath.constData(), "a", stdout)) std::setvbuf(stdout, nullptr, _IOLBF, 0);
        if (std::freopen(logPath.constData(), "a", stderr)) std::setvbuf(stderr, nullptr, _IOLBF, 0);
        QFile::setPermissions(logFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    if (qEnvironmentVariableIsEmpty("QT_MESSAGE_PATTERN")) {
        qputenv("QT_MESSAGE_PATTERN", "[%{time hh:mm:ss.zzz}] %{if-category}%{category}: %{endif}%{message}");
    }

    Zalos::Core::Platform::WindowFrame::applyPlatform();

    using Zalos::Core::Platform::RenderProfile;
    const QByteArray userRhiBackend = qgetenv("QSG_RHI_BACKEND");
    const QByteArray userQuickBackend = qgetenv("QT_QUICK_BACKEND");
    RenderProfile::Inputs renderInputs = RenderProfile::probeSystem();
    RenderProfile renderProfile = RenderProfile::decide(renderInputs);
    if (renderProfile.guarded() && renderProfile.backend == RenderProfile::Backend::Vulkan && userRhiBackend.isEmpty()
        && userQuickBackend.isEmpty()
        && !Zalos::Core::Platform::VulkanProbe::checkCached(renderInputs.wayland ? QStringLiteral("wayland")
                                                                                   : QStringLiteral("xcb"), 5000)) {
        renderInputs.vulkanProbeFailed = true;
        if (renderInputs.backendChoice == QLatin1String("vulkan")) Zalos::Core::Platform::RenderGuard::recordVulkanUnavailable();
        renderProfile = RenderProfile::decide(renderInputs);
    }
    renderProfile.apply();
    std::cerr << "[zalos] renderer: " << RenderProfile::backendName(renderProfile.backend).toStdString()
              << " (" << renderProfile.reason.toStdString() << ")";
    if (!userQuickBackend.isEmpty()) std::cerr << " [overridden by QT_QUICK_BACKEND=" << userQuickBackend.constData() << "]";
    else if (!userRhiBackend.isEmpty()) std::cerr << " [overridden by QSG_RHI_BACKEND=" << userRhiBackend.constData() << "]";
    std::cerr << std::endl;
    if (renderProfile.guarded() && userRhiBackend.isEmpty() && userQuickBackend.isEmpty()) {
        Zalos::Core::Platform::RenderGuard::armRenderCrashMarker(Zalos::Core::Platform::RenderGuard::crashMarkerPath(),
                                                                 renderProfile.backend);
    }

    configureInputMethod();
    setupMinimalPluginPath();

    QGuiApplication app(argc, argv);
    QImageReader::setAllocationLimit(64);
    app.setApplicationName("Zalos");
    app.setOrganizationName("Zalos");
    app.setApplicationVersion(QStringLiteral(ZALOS_APP_VERSION));
    app.setDesktopFileName(QFile::exists(QStringLiteral("/.flatpak-info"))
                               ? QStringLiteral("io.github.cpfriend1721994.zalos")
                               : QStringLiteral("zalos"));
    app.setWindowIcon(QIcon(":/Zalos/assets/icons/zalos.svg"));
    QPixmapCache::setCacheLimit(4096);
    Zalos::Core::Platform::WheelBoost::applyWheelScrollLines(app.styleHints());
    Zalos::Core::Platform::WheelBoost wheelBoost;
    Zalos::Core::Platform::MiddleAutoScroll middleAutoScroll;
    Zalos::Core::Platform::InputActivity inputActivity;
    Zalos::Core::Platform::SwipeBack swipeBack;
    Zalos::Core::Platform::WheelZoom wheelZoom;

    QCommandLineParser parser;
    parser.setApplicationDescription("Zalos - Native Qt6 (C++/QML) messaging client for Zalo on Linux");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption testGuiOption("test-gui", "Run headless GUI sanity check and exit automatically.");
    parser.addOption(testGuiOption);
    QCommandLineOption tabOption("tab", "Select default navigation tab (messages, contacts, cloud).", "name");
    parser.addOption(tabOption);
    QCommandLineOption screenshotOption("screenshot", "Render the main window to an image file and exit (headless verification).", "path");
    parser.addOption(screenshotOption);
    QCommandLineOption screenshotDelayOption("screenshot-delay", "Delay in milliseconds before capturing the screenshot (default 2500).", "ms", "2500");
    parser.addOption(screenshotDelayOption);
    QCommandLineOption hiddenOption("hidden", "Start hidden in the system tray.");
    parser.addOption(hiddenOption);
    QCommandLineOption autostartOption("autostart", "Launched by the desktop's autostart entry (honours \"start minimized\").");
    parser.addOption(autostartOption);
    QCommandLineOption debugOption("debug", "Keep logs on the terminal and let Ctrl+C quit (default: detach, log to file).");
    parser.addOption(debugOption);
    QCommandLineOption forceSyncV2Option("force-sync-v2", "Debug: use phone history Sync v2 directly (same as ZALOS_FORCE_SYNC_V2=1).");
    parser.addOption(forceSyncV2Option);
    parser.addPositionalArgument("url", "zalo:// or zalo.me link to open.", "[url...]");
    parser.process(app);
    QStringList launchUrls;
    for (const QString& arg : parser.positionalArguments()) {
        if (Zalos::Core::Network::DeepLink::isLaunchUrl(arg)) launchUrls << arg;
    }

    if (parser.isSet(testGuiOption)) {
        QTimer::singleShot(1000, &app, &QGuiApplication::quit);
    }

    Zalos::Core::Platform::SingleInstance singleInstance(Zalos::Core::Platform::SingleInstance::defaultId());
    const bool diagnosticRun = parser.isSet(testGuiOption) || parser.isSet(screenshotOption);
    if (!diagnosticRun && qEnvironmentVariable("ZALOS_ALLOW_MULTIPLE") != QLatin1String("1")
        && !singleInstance.start(launchUrls)) {
        std::cout << "Zalos đang chạy: đã chuyển tới cửa sổ hiện có." << std::endl;
        return 0;
    }

    Zalos::Core::Platform::ThemeManager::registerEmojiFallbackFont();
    auto themeManager = new Zalos::Core::Platform::ThemeManager(&app);
    const auto zaloClientOwner = std::make_unique<Zalos::Core::Network::ZaloClient>();
    auto* zaloClient = zaloClientOwner.get();
    QObject::connect(&inputActivity, &Zalos::Core::Platform::InputActivity::activity, zaloClient,
                     &Zalos::Core::Network::ZaloClient::userInputReceived);
    themeManager->setInterfaceScalePercent(zaloClient->interfaceScale());
    zaloClient->messageModel()->setUiScale(themeManager->uiScale());
    QObject::connect(themeManager, &Zalos::Core::Platform::ThemeManager::uiScaleChanged, zaloClient,
                     [zaloClient, themeManager]() {
        zaloClient->messageModel()->setUiScale(themeManager->uiScale());
    });
    auto trayController = new Zalos::Core::Platform::SystemTrayController(&app);
    trayController->seedAvailabilitySync();
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::availabilityChanged, zaloClient,
                     &Zalos::Core::Network::ZaloClient::trayAvailableChanged);
    zaloClient->setLaunchHidden(zaloClient->trayAvailable()
                                && (parser.isSet(hiddenOption)
                                    || (parser.isSet(autostartOption) && zaloClient->startHiddenInTray())));
    zaloClient->storage()->setAvatarMemoryCleaner([]() { Zalos::Core::Platform::AvatarImageProvider::clearMemCache(); });

    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::antiPeekingToggled,
                     zaloClient, &Zalos::Core::Network::ZaloClient::setAntiPeeking);
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::hideStrangersToggled,
                     zaloClient, &Zalos::Core::Network::ZaloClient::setHideStrangers);
    QObject::connect(trayController, &Zalos::Core::Platform::SystemTrayController::notificationsToggled,
                     zaloClient, &Zalos::Core::Network::ZaloClient::setNotifyNewMessage);
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::settingsChanged, trayController,
                     [zaloClient, trayController]() {
        trayController->setAntiPeeking(zaloClient->antiPeeking());
        trayController->setHideStrangers(zaloClient->hideStrangers());
        trayController->setNotificationsEnabled(zaloClient->notifyNewMessage());
    });
    trayController->setAntiPeeking(zaloClient->antiPeeking());
    trayController->setHideStrangers(zaloClient->hideStrangers());
    trayController->setNotificationsEnabled(zaloClient->notifyNewMessage());
    const auto applyTrayIconAppearance = [zaloClient, themeManager, trayController]() {
        trayController->setIconAppearance(zaloClient->trayMonochrome(), themeManager->isDarkMode());
    };
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::settingsChanged, trayController, applyTrayIconAppearance);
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
        zaloClient->markAllConversationsRead();
    });
    if (zaloClient->appLock()) {
        QObject::connect(zaloClient->appLock(), &Zalos::Core::Platform::AppLock::lockedChanged, trayController,
                         [zaloClient, trayController]() { trayController->setLocked(zaloClient->appLock()->locked()); });
        trayController->setLocked(zaloClient->appLock()->locked());
    }
    auto syncTrayOffline = [zaloClient, trayController]() {
        trayController->setOffline(zaloClient->isLoggedIn() && !zaloClient->isConnected());
    };
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::connectionStateChanged, trayController, syncTrayOffline);
    QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::loginStateChanged, trayController, syncTrayOffline);
    syncTrayOffline();

    if (parser.isSet(tabOption)) {
        const QString tab = parser.value(tabOption);
        zaloClient->setCurrentNavigationTab(tab);
        if (tab == "contacts") {
            zaloClient->contactModel()->setCategoryFilter("friends");
        }
    }

    if (qEnvironmentVariable("ZALOS_TEXT_RENDERING").toLower() != "qt") {
        QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    }

#ifdef ZALOS_PLATFORM_ANDROID
    // Registers the Java->C++ callbacks (file picks, notification actions)
    // before any engine singleton can trigger them.
    qputenv("ZALOS_CAM_TRACE", "1");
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
    engine.addImageProvider("avatar", new Zalos::Core::Platform::AvatarImageProvider);
    engine.addImageProvider("cover", new Zalos::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("media", new Zalos::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("icon", new Zalos::Core::Platform::IconImageProvider);
    engine.addImageProvider("qr", new Zalos::Core::Platform::QrImageProvider);
    engine.addImportPath("qrc:/");
    engine.addImportPath("qrc:/qt/qml");

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [trayController, zaloClient, &singleInstance](QObject* obj, const QUrl& objUrl) {
        if (!obj) {
            std::cerr << "Failed to load QML root component: " << objUrl.toString().toStdString() << std::endl;
            QCoreApplication::exit(-1);
            return;
        }

        if (obj) {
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
                if (zaloClient->calls()) {
                    zaloClient->calls()->hangup();
                    zaloClient->calls()->shutdown();
                }
                trayController->shutdown();
                QGuiApplication::quit();
            });
            auto activate = [obj](const QString& token) {
                if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
                QMetaObject::invokeMethod(obj, "showAndActivate");
            };
            QObject::connect(&singleInstance, &Zalos::Core::Platform::SingleInstance::activationRequested, obj, activate);
            QObject::connect(&singleInstance, &Zalos::Core::Platform::SingleInstance::openRequested, zaloClient,
                             [zaloClient](const QString& url) { zaloClient->openDeepLink(url); });
            QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::windowActivationRequested, obj, activate);
        }
    }, Qt::QueuedConnection);

    engine.loadFromModule("Zalos", "Main");
#ifdef ZALOS_PLATFORM_ANDROID
    for (QObject* obj : engine.rootObjects()) {
        if (auto* w = qobject_cast<QQuickWindow*>(obj)) {
            const QScreen* s = w->screen();
            qWarning("[zalos] geometry: win=%d,%d+%dx%d screen=%d,%d+%dx%d avail=%dx%d dpr=%.2f",
                     w->geometry().x(), w->geometry().y(), w->width(), w->height(),
                     s ? s->geometry().x() : -9999, s ? s->geometry().y() : -9999,
                     s ? s->size().width() : -9999, s ? s->size().height() : -9999,
                     s ? s->availableSize().width() : -9999, s ? s->availableSize().height() : -9999,
                     s ? s->devicePixelRatio() : -1.0);
        }
    }
#endif
    for (const QString& url : std::as_const(launchUrls)) zaloClient->openDeepLink(url);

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
            // Only Key_Back is the Android back key. Escape arrives on touch
            // cancellation (IME opening, edge gestures) and must be ignored.
            const bool backKey = ke->key() == Qt::Key_Back;
            if (!backKey) return false;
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

    QObject::connect(&app, &QCoreApplication::aboutToQuit, zaloClient, [zaloClient, trayController]() {
        Zalos::Core::Platform::RenderGuard::markFirstFrame();
        if (zaloClient->calls()) zaloClient->calls()->shutdown();
        trayController->shutdown();
    });

    auto restartArgs = []() {
        QStringList args;
        for (const QString& a : QCoreApplication::arguments().mid(1)) {
            if (a == QLatin1String("--hidden") || a == QLatin1String("--autostart")) continue;
            if (Zalos::Core::Network::DeepLink::isLaunchUrl(a)) continue;
            args << a;
        }
        return args;
    };
    auto restarting = std::make_shared<bool>(false);
    auto performRestart = [&engine, &singleInstance, &launchEnvironment, zaloClient, trayController, restartArgs, restarting]() {
        if (*restarting) return;
        *restarting = true;
        for (QObject* obj : engine.rootObjects()) {
            if (obj) obj->setProperty("forceQuit", true);
        }
        if (zaloClient->calls()) {
            zaloClient->calls()->hangup();
            zaloClient->calls()->shutdown();
        }
        trayController->shutdown();
        const QString trustedAppImage = Zalos::Core::Fs::FileUtils::trustedAppImagePath();
        const QString exe = trustedAppImage.isEmpty() ? QCoreApplication::applicationFilePath() : trustedAppImage;
        singleInstance.release();
        QProcess relaunch;
        relaunch.setProgram(exe);
        relaunch.setArguments(restartArgs());
        relaunch.setProcessEnvironment(launchEnvironment);
        relaunch.startDetached();
        QCoreApplication::exit(0);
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
        auto attemptMarked = std::make_shared<bool>(false);
        auto firstFrameSwapped = std::make_shared<bool>(false);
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
        bgTrimTimer->setInterval(30000);
        QObject::connect(bgTrimTimer, &QTimer::timeout, window, [window, &engine, zaloClient]() {
            if (window->isVisible()) return;
            if (zaloClient->calls() && !zaloClient->calls()->phase().isEmpty()
                && zaloClient->calls()->phase() != QLatin1String("ended")) {
                return;
            }
            zaloClient->trimMemoryForBackground();
            Zalos::Core::Platform::IconImageProvider::clearCaches();
            QPixmapCache::clear();
            engine.trimComponentCache();
            engine.collectGarbage();
            window->releaseResources();
#ifdef __GLIBC__
            malloc_trim(0);
#endif
            markColdAnonymousMappings();
        });
        zaloClient->setWindowVisible(window->isVisible());
        QObject::connect(window, &QWindow::visibleChanged, bgTrimTimer,
                         [bgTrimTimer, zaloClient, attemptMarked, firstFrameSwapped, renderProfile](bool visible) {
            if (visible && !*attemptMarked && !*firstFrameSwapped && renderProfile.guarded()) {
                *attemptMarked = true;
                Zalos::Core::Platform::RenderGuard::markAttempt(renderProfile.backend);
            }
            zaloClient->setWindowVisible(visible);
            if (visible) bgTrimTimer->stop();
            else bgTrimTimer->start();
        });
        if (!window->isVisible()) bgTrimTimer->start();
        QObject::connect(window, &QQuickWindow::sceneGraphError, &app,
                         [renderProfile, performRestart](QQuickWindow::SceneGraphError, const QString& message) {
            std::cerr << "[zalos] scene graph error: " << message.toStdString() << std::endl;
            if (!renderProfile.guarded()) return;
            Zalos::Core::Platform::RenderGuard::recordFailure(renderProfile.backend);
            performRestart();
        });
        QObject::connect(zaloClient, &Zalos::Core::Network::ZaloClient::memoryTrimRequested, &engine, [&engine]() {
            engine.collectGarbage();
            engine.trimComponentCache();
        });
    }

    const QString vulkanNotice = Zalos::Core::Platform::RenderGuard::takeVulkanNotice();
    if (!vulkanNotice.isEmpty()) {
        QTimer::singleShot(2000, zaloClient, [zaloClient, vulkanNotice]() { zaloClient->showRendererFallbackNotice(vulkanNotice); });
    }

    if (parser.isSet(screenshotOption)) {
        const QString shotPath = parser.value(screenshotOption);
        QTimer::singleShot(parser.value(screenshotDelayOption).toInt(), &app, [&engine, shotPath]() {
            for (QObject* obj : engine.rootObjects()) {
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    window->grabWindow().save(shotPath);
                }
            }
            QGuiApplication::quit();
        });
    }

    return app.exec();
}
