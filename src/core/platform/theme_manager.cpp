#include "theme_manager.h"
#include "app_settings.h"
#include "window_frame.h"

#include <QJSEngine>
#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QRawFont>
#include <QProcessEnvironment>
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDBusArgument>
#endif
#include <QStyleHints>
#include <QPointer>
#include <QPalette>
#include <QFile>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFileInfo>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDebug>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace Zalos::Core::Platform {

struct ZaloPalette {
    QRgb accent, accentHover, accentTonal, accentTonalText, rail, chat;
    QRgb surface, card, text, secondaryText, border, bubbleMine;
    QRgb bubbleTheir, hover, selected, pinned, inputFill, inputFillHover;
    QRgb controlFill, controlFillHover, controlBorder, mediaPlaceholder, divider, placeholder;
    QRgb icon, link, railHover, railSelected, timestamp, uiAccent;
    QRgb activeness, uiLink, reactionSurface, inactiveSubtle, inactiveDisabled, activeDisabled;
    QRgb dropOverlay, badge, success, errorBackground, warningBackground;
};

namespace {

constexpr ZaloPalette kLightStandard{
    .accent = 0xFF0068FF, .accentHover = 0xFF0045AD, .accentTonal = 0xFFE5F1FF, .accentTonalText = 0xFF0045AD,
    .rail = 0xFF005AE0, .chat = 0xFFEBECF0, .surface = 0xFFFFFFFF, .card = 0xFFEBECF0,
    .text = 0xFF081B3A, .secondaryText = 0xFF5A6981, .border = 0x1A000000, .bubbleMine = 0xFFE5F1FF,
    .bubbleTheir = 0xFFFFFFFF, .hover = 0xFFF1F2F4, .selected = 0xFFE5F1FF, .pinned = 0xFFF7F8F9,
    .inputFill = 0xFFEBECF0, .inputFillHover = 0xFFE5E7EB, .controlFill = 0xFFFFFFFF, .controlFillHover = 0xFFF3F4F6,
    .controlBorder = 0x2E000000, .mediaPlaceholder = 0xFFDCDFE4, .divider = 0x18000000, .placeholder = 0xFF5C697D,
    .icon = 0xFF5A6981, .link = 0xFF005AE0, .railHover = 0x26000000, .railSelected = 0x40000000,
    .timestamp = 0x33000000, .uiAccent = 0xFF0068FF, .activeness = 0xFF0068FF, .uiLink = 0xFF0068FF,
    .reactionSurface = 0xFFFFFFFF, .inactiveSubtle = 0xFF8A929B, .inactiveDisabled = 0xFFDBDBDB, .activeDisabled = 0xFFADD1FF,
    .dropOverlay = 0xFFF0F7FF, .badge = 0xFFC31818, .success = 0xFF37B361, .errorBackground = 0xFFFBE4E4,
    .warningBackground = 0xFFFFF7E0
};

constexpr ZaloPalette kLightSoft{
    .accent = 0xFF0A64E8, .accentHover = 0xFF0047B0, .accentTonal = 0xFFE1EAF7, .accentTonalText = 0xFF0B4AA6,
    .rail = 0xFF1E5CC0, .chat = 0xFFEDE7DC, .surface = 0xFFFAF7F1, .card = 0xFFEDE7DC,
    .text = 0xFF2A2621, .secondaryText = 0xFF6A6257, .border = 0x1A3A2A10, .bubbleMine = 0xFFDDE8F6,
    .bubbleTheir = 0xFFFBF9F5, .hover = 0xFFF1ECE3, .selected = 0xFFDDE8F6, .pinned = 0xFFF4F0E8,
    .inputFill = 0xFFEDE7DC, .inputFillHover = 0xFFE6DFD2, .controlFill = 0xFFFAF7F1, .controlFillHover = 0xFFF2EEE6,
    .controlBorder = 0x2E3A2A10, .mediaPlaceholder = 0xFFDFD7C8, .divider = 0x183A2A10, .placeholder = 0xFF6A6257,
    .icon = 0xFF6A6257, .link = 0xFF0B4AA6, .railHover = 0x26000000, .railSelected = 0x40000000,
    .timestamp = 0x33000000, .uiAccent = 0xFF0A64E8, .activeness = 0xFF0A64E8, .uiLink = 0xFF0A5AD0,
    .reactionSurface = 0xFFFAF7F1, .inactiveSubtle = 0xFF8E867A, .inactiveDisabled = 0xFFDCD5C9, .activeDisabled = 0xFFB2CBEF,
    .dropOverlay = 0xFFEEF2F8, .badge = 0xFFB8261C, .success = 0xFF3A9E5A, .errorBackground = 0xFFF7E2DA,
    .warningBackground = 0xFFFAF0D8
};

constexpr ZaloPalette kLightHighContrast{
    .accent = 0xFF0050C8, .accentHover = 0xFF003A94, .accentTonal = 0xFFD6E6FF, .accentTonalText = 0xFF002A6B,
    .rail = 0xFF003C99, .chat = 0xFFE2E5EA, .surface = 0xFFFFFFFF, .card = 0xFFE2E5EA,
    .text = 0xFF000000, .secondaryText = 0xFF2E3A48, .border = 0x73000000, .bubbleMine = 0xFFD6E6FF,
    .bubbleTheir = 0xFFFFFFFF, .hover = 0xFFE2E5EA, .selected = 0xFFD6E6FF, .pinned = 0xFFF0F2F5,
    .inputFill = 0xFFE2E5EA, .inputFillHover = 0xFFD5D9E0, .controlFill = 0xFFFFFFFF, .controlFillHover = 0xFFEEF0F3,
    .controlBorder = 0x99000000, .mediaPlaceholder = 0xFFC8CDD5, .divider = 0x59000000, .placeholder = 0xFF36424F,
    .icon = 0xFF1F2A37, .link = 0xFF0040A8, .railHover = 0x40000000, .railSelected = 0x66000000,
    .timestamp = 0x80000000, .uiAccent = 0xFF0050C8, .activeness = 0xFF0050C8, .uiLink = 0xFF0040A8,
    .reactionSurface = 0xFFFFFFFF, .inactiveSubtle = 0xFF56606C, .inactiveDisabled = 0xFFC2C7CE, .activeDisabled = 0xFF8FB2E8,
    .dropOverlay = 0xFFE0ECFF, .badge = 0xFFA80F0F, .success = 0xFF1E7A3D, .errorBackground = 0xFFF9D4D4,
    .warningBackground = 0xFFFCEDC2
};

constexpr ZaloPalette kDarkStandard{
    .accent = 0xFF005AE0, .accentHover = 0xFF3384FF, .accentTonal = 0xFF00378A, .accentTonalText = 0xFF8FBFFF,
    .rail = 0xFF121416, .chat = 0xFF16191D, .surface = 0xFF22262B, .card = 0xFF1D2025,
    .text = 0xFFDFE2E7, .secondaryText = 0xFF9FACBC, .border = 0x1AFFFFFF, .bubbleMine = 0xFF1F344D,
    .bubbleTheir = 0xFF282D33, .hover = 0x0DFFFFFF, .selected = 0xFF1F344D, .pinned = 0x26000000,
    .inputFill = 0xFF16191D, .inputFillHover = 0xFF1D2025, .controlFill = 0xFF16191D, .controlFillHover = 0xFF1D2025,
    .controlBorder = 0x1AFFFFFF, .mediaPlaceholder = 0xFF1D2025, .divider = 0x1AFFFFFF, .placeholder = 0xFF8B98A8,
    .icon = 0xFF9FACBC, .link = 0xFF66A6FF, .railHover = 0x1AFFFFFF, .railSelected = 0x0DFFFFFF,
    .timestamp = 0x0DFFFFFF, .uiAccent = 0xFF0068FF, .activeness = 0xFF66A6FF, .uiLink = 0xFF66A6FF,
    .reactionSurface = 0xFF1D2025, .inactiveSubtle = 0xFF6F7883, .inactiveDisabled = 0xFF333333, .activeDisabled = 0xFF00378A,
    .dropOverlay = 0xFF001029, .badge = 0xFFD63636, .success = 0xFF6ACD8B, .errorBackground = 0xFF3D1515,
    .warningBackground = 0xFF3A2F0A
};

constexpr ZaloPalette kDarkBlack{
    .accent = 0xFF005AE0, .accentHover = 0xFF3384FF, .accentTonal = 0xFF002C6E, .accentTonalText = 0xFF8FBFFF,
    .rail = 0xFF000000, .chat = 0xFF000000, .surface = 0xFF0C0D0F, .card = 0xFF121417,
    .text = 0xFFE4E6EB, .secondaryText = 0xFF9AA4B1, .border = 0x1FFFFFFF, .bubbleMine = 0xFF10294A,
    .bubbleTheir = 0xFF17191C, .hover = 0x12FFFFFF, .selected = 0xFF10294A, .pinned = 0x0AFFFFFF,
    .inputFill = 0xFF1C1F23, .inputFillHover = 0xFF24282D, .controlFill = 0xFF1C1F23, .controlFillHover = 0xFF24282D,
    .controlBorder = 0x1FFFFFFF, .mediaPlaceholder = 0xFF121417, .divider = 0x1AFFFFFF, .placeholder = 0xFF8D97A5,
    .icon = 0xFF9AA4B1, .link = 0xFF66A6FF, .railHover = 0x1AFFFFFF, .railSelected = 0x0DFFFFFF,
    .timestamp = 0x14FFFFFF, .uiAccent = 0xFF0068FF, .activeness = 0xFF66A6FF, .uiLink = 0xFF66A6FF,
    .reactionSurface = 0xFF121417, .inactiveSubtle = 0xFF6B7480, .inactiveDisabled = 0xFF2A2D31, .activeDisabled = 0xFF00306F,
    .dropOverlay = 0xFF000C20, .badge = 0xFFD63636, .success = 0xFF6ACD8B, .errorBackground = 0xFF2E0D0D,
    .warningBackground = 0xFF2B2306
};

constexpr ZaloPalette kDarkHighContrast{
    .accent = 0xFF0A5FE8, .accentHover = 0xFF3D85FF, .accentTonal = 0xFF0B3A80, .accentTonalText = 0xFFCFE2FF,
    .rail = 0xFF0A0B0D, .chat = 0xFF0E1013, .surface = 0xFF1A1D21, .card = 0xFF121418,
    .text = 0xFFFFFFFF, .secondaryText = 0xFFD0D7E0, .border = 0x59FFFFFF, .bubbleMine = 0xFF173A66,
    .bubbleTheir = 0xFF262B31, .hover = 0x1AFFFFFF, .selected = 0xFF173A66, .pinned = 0x14FFFFFF,
    .inputFill = 0xFF262A30, .inputFillHover = 0xFF2E333A, .controlFill = 0xFF262A30, .controlFillHover = 0xFF2E333A,
    .controlBorder = 0x80FFFFFF, .mediaPlaceholder = 0xFF2A2F35, .divider = 0x40FFFFFF, .placeholder = 0xFFBAC4D0,
    .icon = 0xFFD8DEE6, .link = 0xFF9CC7FF, .railHover = 0x26FFFFFF, .railSelected = 0x1AFFFFFF,
    .timestamp = 0x1AFFFFFF, .uiAccent = 0xFF2F7BFF, .activeness = 0xFF9CC7FF, .uiLink = 0xFF9CC7FF,
    .reactionSurface = 0xFF262A30, .inactiveSubtle = 0xFF98A3B0, .inactiveDisabled = 0xFF3D434A, .activeDisabled = 0xFF0B3A80,
    .dropOverlay = 0xFF04193D, .badge = 0xFFC92A2A, .success = 0xFF7DDB9C, .errorBackground = 0xFF4A1717,
    .warningBackground = 0xFF47390C
};

bool isKdeSession();

}

ThemeManager::ThemeManager(QObject* parent)
    : QObject(parent) {
    s_instance = this;
    QObject::connect(this, &QObject::destroyed, [](QObject* gone) {
        if (static_cast<QObject*>(s_instance) == gone) s_instance = nullptr;
    });
    AppSettings::Scope settings;
    m_themeMode = settings.value("appearance/themeMode", 2).toInt();
    m_lightVariant = normalizeVariant(settings.value("appearance/lightVariant", LightStandard).toInt());
    m_darkVariant = normalizeVariant(settings.value("appearance/darkVariant", DarkStandard).toInt());
    m_configuredScale = normalizeScalePercent(settings.value("appearance/interfaceScale", 100).toInt());
    recomputeUiScale();
    m_isGtkEnv = isGtkDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    m_systemIsDark = settings.value("appearance/cachedSystemDark", false).toBool();
    m_systemPalette = QGuiApplication::palette();
    if (paletteIsDark(m_systemPalette)) {
        m_systemIsDark = true;
    }
    const QString cachedAccent = settings.value("appearance/cachedAccentColor").toString();
    if (!cachedAccent.isEmpty()) {
        const QColor c(cachedAccent);
        if (c.isValid()) m_systemAccentColor = c;
    }
    const bool kdeSession = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().contains(QLatin1String("kde"))
                            || qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().contains(QLatin1String("plasma"))
                            || !qEnvironmentVariableIsEmpty("KDE_FULL_SESSION");
    if (!kdeSession) {
        const QString cachedButtonLayout = settings.value("appearance/cachedButtonLayout").toString();
        if (!cachedButtonLayout.isEmpty()) {
            applyWindowButtonLayout(cachedButtonLayout, false);
        }
    }
    settings.remove("appearance/cachedSystemFont");
    m_fontChoice = settings.value("appearance/fontFamily").toString().trimmed();
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, [this]() { m_availableFontFamilies.clear(); });
    const QString cachedFont = installedFamilyName(settings.value("appearance/cachedDesktopFont").toString());
    if (isUsableUiFamily(cachedFont)) m_desktopFontFamily = cachedFont;
    applyFontChoice();

    initSystemThemeDetection();
    detectSystemFont();
    if (!kdeSession) detectWindowButtonLayout();

    if (m_themeMode == 0) {
        setDarkMode(false);
    } else if (m_themeMode == 1) {
        setDarkMode(true);
    } else {
        setDarkMode(m_systemIsDark);
    }
    syncApplicationPalette();
    connect(this, &ThemeManager::themeColorsChanged, this, &ThemeManager::refreshSystemPreview);
    connect(this, &ThemeManager::systemAccentColorChanged, this, &ThemeManager::refreshSystemPreview);
}

void ThemeManager::setThemeMode(int mode) {
    m_themeMode = mode;
    AppSettings::Scope settings;
    settings.setValue("appearance/themeMode", m_themeMode);
    emit themeModeChanged(m_themeMode);

    if (m_themeMode == 0) {
        setDarkMode(false);
    } else if (m_themeMode == 1) {
        setDarkMode(true);
    } else {
        detectGnomeOrPortalTheme();
        detectGtkTheme();
        detectKdeTheme();
        detectSystemAccentColor();
        setDarkMode(m_systemIsDark);
    }
    syncApplicationPalette();
    emit themeColorsChanged();
}

int ThemeManager::normalizeVariant(int variant) {
    return variant >= 0 && variant <= 2 ? variant : 0;
}

void ThemeManager::setLightVariant(int variant) {
    if (variant != normalizeVariant(variant) || variant == m_lightVariant) return;
    m_lightVariant = variant;
    AppSettings::Scope().setValue("appearance/lightVariant", m_lightVariant);
    emit themeVariantChanged();
    if (m_themeMode == ZaloLight) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
}

void ThemeManager::setDarkVariant(int variant) {
    if (variant != normalizeVariant(variant) || variant == m_darkVariant) return;
    m_darkVariant = variant;
    AppSettings::Scope().setValue("appearance/darkVariant", m_darkVariant);
    emit themeVariantChanged();
    if (m_themeMode == ZaloDark) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
}

void ThemeManager::setDarkMode(bool dark) {
    if (m_isDarkMode != dark) {
        m_isDarkMode = dark;
        syncApplicationPalette();
        emit darkModeChanged(m_isDarkMode);
        emit themeColorsChanged();
    }
}

void ThemeManager::setSystemFontFamily(const QString& family) {
    if (m_systemFontFamily != family && !family.isEmpty()) {
        m_systemFontFamily = family;
        applyEmojiFallbackToFamily(m_systemFontFamily);
        QFont font = QGuiApplication::font();
        const QString fallback = fallbackUiFamily();
        QStringList families{m_systemFontFamily};
        if (!fallback.isEmpty() && fallback.compare(m_systemFontFamily, Qt::CaseInsensitive) != 0) families << fallback;
        font.setFamilies(families);
        QGuiApplication::setFont(font);
        emit systemFontFamilyChanged(m_systemFontFamily);
    }
}

namespace {

QString& cachedEmojiFallbackFamily() {
    static QString family;
    return family;
}

QString findBundledFontPath(const QString& fileName) {
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates{
        appDir + QStringLiteral("/../share/zalos/fonts/") + fileName,
        appDir + QStringLiteral("/assets/fonts/") + fileName,
        appDir + QStringLiteral("/../assets/fonts/") + fileName,
    };
    const QString located = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                   QStringLiteral("zalos/fonts/") + fileName);
    if (!located.isEmpty()) candidates << located;
#ifdef ZALOS_SOURCE_DIR
    candidates << QStringLiteral(ZALOS_SOURCE_DIR "/assets/fonts/") + fileName;
#endif
    for (const QString& path : candidates) {
        if (!path.isEmpty() && QFileInfo::exists(path)) return path;
    }
    return {};
}

QString findBundledEmojiFontPath() {
    return findBundledFontPath(QStringLiteral("ZalosEmoji-CBDT.ttf"));
}

}

QString ThemeManager::registerEmojiFallbackFont() {
    QString& family = cachedEmojiFallbackFamily();
    if (family.isEmpty()) {
        const QString path = findBundledEmojiFontPath();
        if (!path.isEmpty()) {
            const int id = QFontDatabase::addApplicationFont(path);
            if (id >= 0) {
                const QStringList families = QFontDatabase::applicationFontFamilies(id);
                if (!families.isEmpty()) family = families.first();
            }
        }
    }
    if (!family.isEmpty()) {
        const QStringList bases{
            QGuiApplication::font().family(),
            QStringLiteral("Sans Serif"),
            QStringLiteral("sans-serif"),
            QStringLiteral("Inter"),
            QStringLiteral("Noto Sans"),
            QStringLiteral("Cantarell"),
            QStringLiteral("Ubuntu"),
            QStringLiteral("Liberation Sans"),
            QStringLiteral("DejaVu Sans"),
        };
        for (const QString& base : bases) {
            applyEmojiFallbackToFamily(base);
        }
    }
    return family;
}

QString ThemeManager::installedFamilyName(const QString& family) {
    const QString wanted = family.trimmed();
    if (wanted.isEmpty()) return {};
    for (const QString& entry : QFontDatabase::families()) {
        QString name = entry;
        const int bracket = name.indexOf(QLatin1String(" ["));
        if (bracket > 0) name.truncate(bracket);
        if (name.compare(wanted, Qt::CaseInsensitive) == 0) return name;
    }
    return {};
}

bool ThemeManager::isEmojiOrSymbolFamily(const QString& family) {
    const QString f = family.trimmed();
    if (f.isEmpty()) return false;
    if (f.contains(QLatin1String("emoji"), Qt::CaseInsensitive)) return true;
    const QString& bundledEmoji = cachedEmojiFallbackFamily();
    if (!bundledEmoji.isEmpty() && f.compare(bundledEmoji, Qt::CaseInsensitive) == 0) return true;
    static const QStringList kSymbolFamilies{
        QStringLiteral("Symbol"), QStringLiteral("Standard Symbols PS"), QStringLiteral("Standard Symbols L"),
        QStringLiteral("OpenSymbol"), QStringLiteral("Webdings"), QStringLiteral("Wingdings"),
        QStringLiteral("Noto Sans Symbols"), QStringLiteral("Noto Sans Symbols 2"), QStringLiteral("Noto Sans Math"),
        QStringLiteral("Noto Music")};
    for (const QString& s : kSymbolFamilies) {
        if (f.compare(s, Qt::CaseInsensitive) == 0) return true;
    }
    const QList<QFontDatabase::WritingSystem> systems = QFontDatabase::writingSystems(f);
    return systems.size() == 1 && systems.first() == QFontDatabase::Symbol;
}

bool ThemeManager::isUsableUiFamily(const QString& family) {
    const QString name = installedFamilyName(family);
    if (name.isEmpty() || isEmojiOrSymbolFamily(name)) return false;
    QFont probe(name);
    probe.setStyleStrategy(QFont::NoFontMerging);
    const QRawFont raw = QRawFont::fromFont(probe);
    if (!raw.isValid()) return false;
    for (const char16_t c : {u'a', u'\u1EA1', u'\u01B0', u'\u01A1', u'\u0111', u'\u1EC5'}) {
        if (!raw.supportsCharacter(QChar(c))) return false;
    }
    return true;
}

QString ThemeManager::chooseUiFont(const QStringList& specs, const std::function<bool(const QString&)>& usable,
                                   const QString& fallback) {
    for (const QString& spec : specs) {
        const QString family = familyFromFontSpec(spec);
        if (!family.isEmpty() && usable && usable(family)) return family;
    }
    return fallback;
}

QString ThemeManager::fallbackUiFamily() {
    static QString family;
    if (!family.isEmpty()) return family;
    const QString noto = QStringLiteral("Noto Sans");
    const QString installed = installedFamilyName(noto);
    if (!installed.isEmpty()) {
        family = installed;
        return family;
    }
    const QString path = findBundledFontPath(QStringLiteral("NotoSans-VF.ttf"));
    if (!path.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(path);
        const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
        if (!families.isEmpty()) {
            family = families.first();
            return family;
        }
    }
    return QGuiApplication::font().family();
}

void ThemeManager::applyEmojiFallbackToFamily(const QString& family) {
    const QString& emojiFamily = cachedEmojiFallbackFamily();
    if (emojiFamily.isEmpty() || family.isEmpty() || family == emojiFamily) return;
    QStringList subs = QFont::substitutes(family);
    if (!subs.contains(emojiFamily)) {
        QFont::insertSubstitution(family, emojiFamily);
    }
}

void ThemeManager::syncApplicationPalette() {
    QPalette pal;
    const QColor bg = backgroundColor();
    const QColor txt = textColor();
    const QColor base = inputFillColor();
    const QColor card = cardBackgroundColor();
    const QColor accent = accentColor();
    const QColor placeholder = placeholderColor();

    pal.setColor(QPalette::Window, bg);
    pal.setColor(QPalette::WindowText, txt);
    pal.setColor(QPalette::Base, base);
    pal.setColor(QPalette::AlternateBase, card);
    pal.setColor(QPalette::Text, txt);
    pal.setColor(QPalette::Button, card);
    pal.setColor(QPalette::ButtonText, txt);
    pal.setColor(QPalette::PlaceholderText, placeholder);
    pal.setColor(QPalette::Highlight, accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, m_isDarkMode ? QColor("#2B2E33") : QColor("#FFFFFF"));
    pal.setColor(QPalette::ToolTipText, txt);

    const QColor disabledTxt = m_isDarkMode ? QColor("#666D77") : QColor("#9AA4B2");
    pal.setColor(QPalette::Disabled, QPalette::WindowText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Text, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Highlight, m_isDarkMode ? QColor("#2A3E59") : QColor("#BDD7FF"));

    QGuiApplication::setPalette(pal);
}

void ThemeManager::toggleTheme() {
    setThemeMode(m_isDarkMode ? 0 : 1);
}

bool ThemeManager::isWayland() const {
    const QString platformName = QGuiApplication::platformName();
    if (platformName.contains("wayland", Qt::CaseInsensitive)) {
        return true;
    }
    const auto env = QProcessEnvironment::systemEnvironment();
    return env.value("XDG_SESSION_TYPE").compare("wayland", Qt::CaseInsensitive) == 0;
}

bool ThemeManager::isGtkDesktop(const QString& desktopEnv) {
    return WindowFrame::isGtkDesktop(desktopEnv);
}

bool ThemeManager::isGtkEnvironment() const {
    return m_isGtkEnv;
}

bool ThemeManager::paletteIsDark(const QPalette& pal) {
    const QColor win = pal.color(QPalette::Window);
    if (!win.isValid()) return false;
    return 0.299 * win.red() + 0.587 * win.green() + 0.114 * win.blue() < 128.0;
}

QPalette ThemeManager::adwaitaPalette(bool dark) {
    static const QPalette cachedDark = buildAdwaitaPalette(true);
    static const QPalette cachedLight = buildAdwaitaPalette(false);
    return dark ? cachedDark : cachedLight;
}

QPalette ThemeManager::buildAdwaitaPalette(bool dark) {
    QPalette pal;
    if (dark) {
        pal.setColor(QPalette::Window, QColor("#242424"));
        pal.setColor(QPalette::Base, QColor("#1E1E1E"));
        pal.setColor(QPalette::AlternateBase, QColor("#303030"));
        pal.setColor(QPalette::WindowText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Text, QColor("#FFFFFF"));
        pal.setColor(QPalette::PlaceholderText, QColor("#9A9996"));
    } else {
        pal.setColor(QPalette::Window, QColor("#FAFAFA"));
        pal.setColor(QPalette::Base, QColor("#FFFFFF"));
        pal.setColor(QPalette::AlternateBase, QColor("#EBEBEB"));
        pal.setColor(QPalette::WindowText, QColor("#323232"));
        pal.setColor(QPalette::Text, QColor("#323232"));
        pal.setColor(QPalette::PlaceholderText, QColor("#636363"));
    }
    return pal;
}

QColor ThemeManager::systemPaletteColor(QPalette::ColorRole role) const {
    if (m_gtkCssRoles.valid && m_gtkCssRoles.dark == m_isDarkMode) {
        switch (role) {
        case QPalette::Window:
            return m_gtkCssRoles.window;
        case QPalette::WindowText:
        case QPalette::Text:
            return m_gtkCssRoles.windowText;
        case QPalette::Base:
            return m_gtkCssRoles.base;
        case QPalette::AlternateBase:
            return m_gtkCssRoles.alternateBase;
        default:
            return {};
        }
    }
    if (m_hasExplicitSystemPalette) {
        const QColor win = m_systemPalette.color(QPalette::Window);
        if (win.isValid() && paletteIsDark(m_systemPalette) == m_isDarkMode) {
            return m_systemPalette.color(role);
        }
    }
    if (m_isGtkEnv) {
        if (!isKdeSession()) {
            switch (role) {
            case QPalette::Window:
            case QPalette::WindowText:
            case QPalette::Text:
            case QPalette::Base:
            case QPalette::AlternateBase:
            case QPalette::PlaceholderText:
                return adwaitaPalette(m_isDarkMode).color(role);
            default:
                return {};
            }
        }
    }
    const QColor win = m_systemPalette.color(QPalette::Window);
    if (!win.isValid() || paletteIsDark(m_systemPalette) != m_isDarkMode) return QColor();
    return m_systemPalette.color(role);
}

namespace {

const ZaloPalette* paletteFor(int mode, int variant) {
    static constexpr const ZaloPalette* light[] = {&kLightStandard, &kLightSoft, &kLightHighContrast};
    static constexpr const ZaloPalette* dark[] = {&kDarkStandard, &kDarkBlack, &kDarkHighContrast};
    const int v = ThemeManager::normalizeVariant(variant);
    if (mode == ThemeManager::ZaloLight) return light[v];
    if (mode == ThemeManager::ZaloDark) return dark[v];
    return nullptr;
}

}

const ZaloPalette* ThemeManager::zaloPalette() const {
    return paletteFor(m_themeMode, m_themeMode == ZaloDark ? m_darkVariant : m_lightVariant);
}

QColor ThemeManager::previewColor(int mode, int variant, const QString& role) const {
    const ZaloPalette* p = paletteFor(mode, variant);
    if (!p) return {};
    if (role == QLatin1String("surface")) return QColor::fromRgba(p->surface);
    if (role == QLatin1String("rail")) return QColor::fromRgba(p->rail);
    if (role == QLatin1String("chat")) return QColor::fromRgba(p->chat);
    if (role == QLatin1String("bubbleMine")) return QColor::fromRgba(p->bubbleMine);
    return {};
}

QVariantMap ThemeManager::computeSystemPreview() const {
    auto* self = const_cast<ThemeManager*>(this);
    const int mode = m_themeMode;
    const bool dark = m_isDarkMode;
    self->m_themeMode = SystemTheme;
    self->m_isDarkMode = m_systemIsDark;
    const QVariantMap out{
        {QStringLiteral("dark"), m_systemIsDark},
        {QStringLiteral("surface"), surfaceColor()},
        {QStringLiteral("rail"), railBackgroundColor()},
        {QStringLiteral("chat"), chatBackgroundColor()},
        {QStringLiteral("bubbleMine"), chatBubbleMine()},
    };
    self->m_themeMode = mode;
    self->m_isDarkMode = dark;
    return out;
}

QColor ThemeManager::systemPreviewColor(const QString& role) const {
    const QVariant v = systemPreview().value(role);
    return v.canConvert<QColor>() ? v.value<QColor>() : QColor();
}

bool ThemeManager::systemPreviewDark() const {
    return systemPreview().value(QStringLiteral("dark")).toBool();
}

QString ThemeManager::uiLinkColorHex() const {
    return uiLinkColor().name(QColor::HexRgb);
}

QVariantMap ThemeManager::systemPreview() const {
    if (m_systemPreview.isEmpty()) m_systemPreview = computeSystemPreview();
    return m_systemPreview;
}

void ThemeManager::refreshSystemPreview() {
    QVariantMap next = computeSystemPreview();
    if (next == m_systemPreview) return;
    m_systemPreview = std::move(next);
    emit systemPreviewChanged();
}

bool ThemeManager::hasSystemButtonColor() const {
    return m_themeMode == SystemTheme
           && m_systemPalette.color(QPalette::Button).isValid()
           && paletteIsDark(m_systemPalette) == m_isDarkMode
           && !m_isGtkEnv;
}

QColor ThemeManager::buttonFillColor() const {
    return hasSystemButtonColor() ? m_systemPalette.color(QPalette::Button) : accentColor();
}

QColor ThemeManager::buttonHoverColor() const {
    return hasSystemButtonColor() ? buttonFillColor().darker(110) : accentHoverColor();
}

QColor ThemeManager::buttonTextColor() const {
    const QColor fill = buttonFillColor();
    const QColor white(QStringLiteral("#FFFFFF"));
    const QColor dark(QStringLiteral("#111827"));
    return contrastRatio(white, fill) >= contrastRatio(dark, fill) ? white : dark;
}

QColor ThemeManager::selectionTextColor() const {
    const QColor bg = accentColor();
    const QColor white(QStringLiteral("#FFFFFF"));
    const QColor dark(QStringLiteral("#111827"));
    return contrastRatio(white, bg) >= contrastRatio(dark, bg) ? white : dark;
}

QColor ThemeManager::disabledButtonFillColor() const {
    if (!hasSystemButtonColor()) return controlFillColor();
    QColor fill = m_systemPalette.color(QPalette::Disabled, QPalette::Button);
    if (!fill.isValid()) fill = m_systemPalette.color(QPalette::Button);
    const bool fillDark = fill.isValid() && (0.299 * fill.red() + 0.587 * fill.green() + 0.114 * fill.blue() < 128.0);
    if (!fill.isValid() || fillDark != m_isDarkMode) return controlFillColor();
    return fill;
}

QColor ThemeManager::disabledButtonTextColor() const {
    const QColor fill = disabledButtonFillColor();
    QColor text = secondaryTextColor();
    if (hasSystemButtonColor()) {
        QColor sysText = m_systemPalette.color(QPalette::Disabled, QPalette::ButtonText);
        if (!sysText.isValid()) sysText = m_systemPalette.color(QPalette::ButtonText);
        const bool textDark = sysText.isValid() && (0.299 * sysText.red() + 0.587 * sysText.green() + 0.114 * sysText.blue() < 128.0);
        if (sysText.isValid() && textDark == !m_isDarkMode) text = sysText;
    }
    return ensureContrast(text, fill, 3.0, m_isDarkMode);
}

QColor ThemeManager::secondaryButtonFillColor() const {
    if (hasSystemButtonColor()) return m_systemPalette.color(QPalette::Button);
    return controlFillColor();
}

QColor ThemeManager::secondaryButtonHoverColor() const {
    if (!hasSystemButtonColor()) return controlFillHoverColor();
    const QColor base = m_systemPalette.color(QPalette::Button);
    return base.lightnessF() > 0.5 ? base.darker(106) : base.lighter(120);
}

QColor ThemeManager::secondaryButtonBorderColor() const {
    return controlBorderColor();
}

QColor ThemeManager::secondaryButtonTextColor() const {
    const QColor fill = secondaryButtonFillColor();
    const QColor candidate = hasSystemButtonColor() ? m_systemPalette.color(QPalette::ButtonText) : textColor();
    return ensureContrast(candidate.isValid() ? candidate : textColor(), fill, 4.5, m_isDarkMode);
}

QColor ThemeManager::tonalButtonFillColor() const {
    if (!hasSystemButtonColor()) return accentTonalColor();
    QColor fill = m_systemPalette.color(QPalette::Highlight);
    fill.setAlpha(48);
    return fill;
}

QColor ThemeManager::tonalButtonHoverColor() const {
    if (!hasSystemButtonColor()) return accentTonalColor().darker(106);
    QColor fill = m_systemPalette.color(QPalette::Highlight);
    fill.setAlpha(80);
    return fill;
}

QColor ThemeManager::primaryColor() const {
    if (m_themeMode == 2 && m_systemAccentColor.isValid()) {
        return m_systemAccentColor;
    }
    return QColor("#0068FF");
}

QColor ThemeManager::accentColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->accent);
    if (m_systemAccentColor.isValid()) return m_systemAccentColor;
    return m_isDarkMode ? QColor("#3384FF") : QColor("#0068FF");
}

namespace {

double srgbToLinear(double c) {
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double linearToSrgb(double c) {
    c = std::clamp(c, 0.0, 1.0);
    return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

double relativeLuminance(const QColor& c) {
    return 0.2126 * srgbToLinear(c.redF()) + 0.7152 * srgbToLinear(c.greenF()) + 0.0722 * srgbToLinear(c.blueF());
}

QColor compositeOver(const QColor& fg, const QColor& bg) {
    if (fg.alpha() >= 255) return fg;
    const double a = fg.alphaF();
    return QColor::fromRgbF(
        fg.redF() * a + bg.redF() * (1.0 - a),
        fg.greenF() * a + bg.greenF() * (1.0 - a),
        fg.blueF() * a + bg.blueF() * (1.0 - a),
        1.0);
}

struct OklabColor {
    double L{0.0};
    double a{0.0};
    double b{0.0};
};

OklabColor rgbToOklab(const QColor& c) {
    const double r = srgbToLinear(c.redF());
    const double g = srgbToLinear(c.greenF());
    const double b = srgbToLinear(c.blueF());
    const double l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
    const double m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
    const double s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;
    const double l_ = std::cbrt(std::max(0.0, l));
    const double m_ = std::cbrt(std::max(0.0, m));
    const double s_ = std::cbrt(std::max(0.0, s));
    return {
        0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
        1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
        0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_
    };
}

bool oklabToLinearRgb(double L, double a, double b, double* outR, double* outG, double* outB) {
    const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
    const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
    const double s_ = L - 0.0894841775 * a - 1.2914855480 * b;
    const double l = l_ * l_ * l_;
    const double m = m_ * m_ * m_;
    const double s = s_ * s_ * s_;
    *outR = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    *outG = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    *outB = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
    return *outR >= -1e-6 && *outR <= 1.0 + 1e-6
           && *outG >= -1e-6 && *outG <= 1.0 + 1.0e-6
           && *outB >= -1e-6 && *outB <= 1.0 + 1e-6;
}

}

int ThemeManager::normalizeScalePercent(int pct) {
    if (pct < kMinInterfaceScale || pct > kMaxInterfaceScale) return 100;
    return std::clamp(((pct + 2) / kInterfaceScaleStep) * kInterfaceScaleStep,
                      kMinInterfaceScale, kMaxInterfaceScale);
}

void ThemeManager::setInterfaceScalePercent(int pct) {
    const int normalized = normalizeScalePercent(pct);
    if (m_configuredScale == normalized) return;
    m_configuredScale = normalized;
    recomputeUiScale();
}

void ThemeManager::recomputeUiScale() {
    int nextEff = m_configuredScale;
#ifdef ZALOS_PLATFORM_ANDROID
    // The desktop layout is width-budgeted (e.g. a dp(368) sidebar); scaling
    // above 100% overflows a phone screen. Allow shrinking only.
    if (nextEff > 100) nextEff = 100;
#endif
    const qreal nextUi = nextEff / 100.0;
    const bool changed = (m_effectiveScale != nextEff) || (std::abs(m_uiScale - nextUi) > 0.0001);
    m_effectiveScale = nextEff;
    m_uiScale = nextUi;
    if (changed) emit uiScaleChanged();
}

double ThemeManager::contrastRatio(const QColor& fg, const QColor& bg) {
    if (!fg.isValid() || !bg.isValid()) return 1.0;
    const QColor effBg = bg.alpha() < 255 ? QColor(bg.red(), bg.green(), bg.blue(), 255) : bg;
    const QColor effFg = fg.alpha() < 255 ? compositeOver(fg, effBg) : fg;
    const double l1 = relativeLuminance(effFg);
    const double l2 = relativeLuminance(effBg);
    return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

double ThemeManager::oklabLightness(const QColor& color) {
    if (!color.isValid()) return 0.0;
    return rgbToOklab(color).L;
}

QColor ThemeManager::liftLightness(const QColor& color, double deltaL) {
    if (!color.isValid()) return color;
    const OklabColor lab = rgbToOklab(color);
    const double targetL = std::clamp(lab.L + deltaL, 0.0, 1.0);
    double r = 0.0, g = 0.0, b = 0.0;
    if (!oklabToLinearRgb(targetL, lab.a, lab.b, &r, &g, &b)) {
        double lo = 0.0;
        double hi = 1.0;
        for (int i = 0; i < 16; ++i) {
            const double mid = 0.5 * (lo + hi);
            double tr = 0.0, tg = 0.0, tb = 0.0;
            if (oklabToLinearRgb(targetL, lab.a * mid, lab.b * mid, &tr, &tg, &tb)) lo = mid;
            else hi = mid;
        }
        oklabToLinearRgb(targetL, lab.a * lo, lab.b * lo, &r, &g, &b);
    }
    return QColor::fromRgbF(linearToSrgb(r), linearToSrgb(g), linearToSrgb(b), color.alphaF());
}

QColor ThemeManager::ensureContrast(const QColor& fg, const QColor& bg, double minRatio, bool preferLighter) {
    if (!bg.isValid()) return fg;
    const QColor base = fg.isValid() ? compositeOver(fg, bg) : (preferLighter ? QColor("#FFFFFF") : QColor("#000000"));
    if (contrastRatio(base, bg) >= minRatio) return base;

    auto searchDirection = [&](bool lighter) -> QColor {
        const double curL = oklabLightness(base);
        const double maxSpan = lighter ? (1.0 - curL) : curL;
        if (maxSpan <= 1e-4) return {};
        const QColor limit = liftLightness(base, lighter ? maxSpan : -maxSpan);
        if (contrastRatio(limit, bg) < minRatio) return {};
        double lo = 0.0;
        double hi = maxSpan;
        QColor best = limit;
        for (int i = 0; i < 16; ++i) {
            const double mid = 0.5 * (lo + hi);
            const QColor cand = liftLightness(base, lighter ? mid : -mid);
            if (contrastRatio(cand, bg) >= minRatio) {
                best = cand;
                hi = mid;
            } else {
                lo = mid;
            }
        }
        return best;
    };

    const QColor primary = searchDirection(preferLighter);
    if (primary.isValid()) return primary;
    const QColor fallback = searchDirection(!preferLighter);
    if (fallback.isValid()) return fallback;
    return contrastRatio(QColor("#FFFFFF"), bg) >= contrastRatio(QColor("#000000"), bg)
        ? QColor("#FFFFFF") : QColor("#000000");
}

QColor ThemeManager::accentHoverColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->accentHover);
    return liftLightness(accentColor(), m_isDarkMode ? 0.07 : -0.07);
}

QColor ThemeManager::accentTonalColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->accentTonal);
    QColor acc = accentColor();
    return m_isDarkMode ? QColor(acc.red(), acc.green(), acc.blue(), 60)
                        : QColor(acc.red(), acc.green(), acc.blue(), 35);
}

QColor ThemeManager::accentTonalTextColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->accentTonalText);
    const QColor effectiveBg = compositeOver(accentTonalColor(), cardBackgroundColor());
    return ensureContrast(accentColor(), effectiveBg, 4.5, m_isDarkMode);
}

QColor ThemeManager::tonalButtonTextColor() const {
    if (!hasSystemButtonColor()) {
        if (zaloPalette()) return accentTonalTextColor();
    }
    const QColor effectiveBg = compositeOver(tonalButtonFillColor(), cardBackgroundColor());
    const QColor candidate = hasSystemButtonColor() ? m_systemPalette.color(QPalette::Highlight) : accentColor();
    return ensureContrast(candidate.isValid() ? candidate : accentColor(), effectiveBg, 4.5, m_isDarkMode);
}

QColor ThemeManager::railBackgroundColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->rail);
    if (m_isDarkMode) {
        const QColor surf = surfaceColor();
        return oklabLightness(surf) >= 0.21 ? liftLightness(surf, -0.055) : liftLightness(surf, -0.035);
    }
    return accentColor().darker(115);
}

bool ThemeManager::railIsLight() const {
    return relativeLuminance(railBackgroundColor()) > 0.45;
}

QColor ThemeManager::railForegroundColor() const {
    return railIsLight() ? QColor(QStringLiteral("#1F2937")) : QColor(QStringLiteral("#FFFFFF"));
}

QColor ThemeManager::railSurfaceTint() const {
    QColor c = railForegroundColor();
    c.setAlphaF(0.16f);
    return c;
}

QColor ThemeManager::railSurfaceActiveTint() const {
    QColor c = railForegroundColor();
    c.setAlphaF(0.28f);
    return c;
}

QColor ThemeManager::chatBackgroundColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->chat);
    if (m_isDarkMode) {
        const QColor base = systemPaletteColor(QPalette::Base);
        if (base.isValid()) return base;
        const QColor win = systemPaletteColor(QPalette::Window);
        return win.isValid() ? win : QColor("#16191D");
    }
    const QColor surf = surfaceColor();
    QColor win = systemPaletteColor(QPalette::AlternateBase);
    if (!win.isValid()) win = systemPaletteColor(QPalette::Window);
    if (win.isValid() && oklabLightness(surf) - oklabLightness(win) >= 0.035) return win;
    return liftLightness(surf, -0.045);
}

QColor ThemeManager::backgroundColor() const {
    return surfaceColor();
}

QColor ThemeManager::surfaceColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->surface);
    QColor win = systemPaletteColor(QPalette::Window);
    if (!win.isValid()) return m_isDarkMode ? QColor("#22262B") : QColor("#FFFFFF");
    if (m_isDarkMode) {
        const QColor chat = chatBackgroundColor();
        if (oklabLightness(win) - oklabLightness(chat) < 0.055) {
            return liftLightness(chat, 0.06);
        }
    }
    return win;
}

QColor ThemeManager::cardBackgroundColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->card);
    const QColor surf = surfaceColor();
    const QColor alt = systemPaletteColor(QPalette::AlternateBase);
    const bool altMatchesMode = m_isDarkMode ? (oklabLightness(alt) < 0.5) : (oklabLightness(alt) > 0.5);
    if (alt.isValid() && altMatchesMode && std::abs(oklabLightness(alt) - oklabLightness(surf)) >= 0.03) return alt;
    return liftLightness(surf, -0.035);
}

QColor ThemeManager::textColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->text);
    const QColor fg = systemPaletteColor(QPalette::WindowText);
    const QColor surf = surfaceColor();
    return ensureContrast(fg.isValid() ? fg : (m_isDarkMode ? QColor("#DFE2E7") : QColor("#081B3A")),
                          surf, 4.5, m_isDarkMode);
}

QColor ThemeManager::secondaryTextColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->secondaryText);
    const QColor surf = surfaceColor();
    const QColor t = systemPaletteColor(QPalette::WindowText);
    const QColor c = t.isValid() ? QColor(t.red(), t.green(), t.blue(), 190)
                                 : (m_isDarkMode ? QColor("#9FACBC") : QColor("#5A6981"));
    return ensureContrast(c, surf, 4.5, m_isDarkMode);
}

QColor ThemeManager::borderColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->border);
    return m_isDarkMode ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 28);
}

QColor ThemeManager::chatBubbleMine() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->bubbleMine);
    QColor acc = accentColor();
    return m_isDarkMode ? QColor(acc.red(), acc.green(), acc.blue(), 75)
                        : QColor(acc.red(), acc.green(), acc.blue(), 40);
}

QColor ThemeManager::chatBubbleTheir() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->bubbleTheir);
    if (m_isDarkMode) {
        const QColor chat = chatBackgroundColor();
        const QColor win = systemPaletteColor(QPalette::Window);
        if (win.isValid() && oklabLightness(win) - oklabLightness(chat) >= 0.095) return win;
        return liftLightness(chat, 0.095);
    }
    const QColor base = systemPaletteColor(QPalette::Base);
    const QColor chat = chatBackgroundColor();
    if (base.isValid() && oklabLightness(base) - oklabLightness(chat) >= 0.04) return base;
    return QColor("#FFFFFF");
}

QColor ThemeManager::hoverColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->hover);
    return m_isDarkMode ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 15);
}

QColor ThemeManager::selectedColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->selected);
    QColor acc = accentColor();
    return QColor(acc.red(), acc.green(), acc.blue(), m_isDarkMode ? 50 : 35);
}

QColor ThemeManager::pinnedColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->pinned);
    return m_isDarkMode ? QColor(0, 0, 0, 45) : QColor(0, 0, 0, 15);
}

QColor ThemeManager::inputFillColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->inputFill);
    const QColor surf = surfaceColor();
    if (m_isDarkMode) {
        const QColor base = systemPaletteColor(QPalette::Base);
        if (base.isValid() && std::abs(oklabLightness(base) - oklabLightness(surf)) >= 0.045) return base;
        return oklabLightness(surf) >= 0.22 ? liftLightness(surf, -0.05) : liftLightness(surf, 0.055);
    }
    const QColor alt = systemPaletteColor(QPalette::AlternateBase);
    const bool altMatchesMode = m_isDarkMode ? (oklabLightness(alt) < 0.5) : (oklabLightness(alt) > 0.5);
    if (alt.isValid() && altMatchesMode && std::abs(oklabLightness(alt) - oklabLightness(surf)) >= 0.04) return alt;
    return liftLightness(surf, -0.055);
}

QColor ThemeManager::inputFillHoverColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->inputFillHover);
    return cardBackgroundColor();
}

QColor ThemeManager::controlFillColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->controlFill);
    return m_isDarkMode ? inputFillColor() : surfaceColor();
}

QColor ThemeManager::controlFillHoverColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->controlFillHover);
    if (m_isDarkMode) return inputFillHoverColor();
    return liftLightness(surfaceColor(), -0.02);
}

QColor ThemeManager::controlBorderColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->controlBorder);
    if (m_isDarkMode) return borderColor();
    return QColor(0, 0, 0, 46);
}

QColor ThemeManager::mediaPlaceholderColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->mediaPlaceholder);
    if (m_isDarkMode) return cardBackgroundColor();
    return liftLightness(chatBackgroundColor(), -0.05);
}

QColor ThemeManager::dividerColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->divider);
    return m_isDarkMode ? QColor(255, 255, 255, 20) : QColor(0, 0, 0, 22);
}

QColor ThemeManager::placeholderColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->placeholder);
    const QColor surf = surfaceColor();
    const QColor inBg = inputFillColor();
    const QColor raw = systemPaletteColor(QPalette::PlaceholderText);
    const QColor seed = (raw.isValid() && raw.alpha() >= 100) ? raw : (m_isDarkMode ? QColor("#8B98A8") : QColor("#5C697D"));
    QColor out = ensureContrast(seed, surf, 4.5, m_isDarkMode);
    if (contrastRatio(out, inBg) < 4.5) out = ensureContrast(out, inBg, 4.5, m_isDarkMode);
    if (contrastRatio(out, surf) < 4.5 || contrastRatio(out, inBg) < 4.5) {
        return m_isDarkMode ? QColor("#C6CFD9") : QColor("#495566");
    }
    return out;
}

QColor ThemeManager::iconColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->icon);
    return secondaryTextColor();
}

QColor ThemeManager::linkColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->link);
    const QColor l = systemPaletteColor(QPalette::Link);
    const QColor candidate = l.isValid() ? l : accentColor();
    QColor out = ensureContrast(candidate, surfaceColor(), 4.5, m_isDarkMode);
    if (contrastRatio(out, cardBackgroundColor()) < 4.5) {
        out = ensureContrast(out, cardBackgroundColor(), 4.5, m_isDarkMode);
    }
    return out;
}

QColor ThemeManager::badgeColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->badge);
    return QColor(m_isDarkMode ? "#D63636" : "#C31818");
}

QColor ThemeManager::successColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->success);
    return QColor(m_isDarkMode ? "#6ACD8B" : "#37B361");
}

QColor ThemeManager::errorBackgroundColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->errorBackground);
    return QColor(m_isDarkMode ? "#3D1515" : "#FBE4E4");
}

QColor ThemeManager::warningBackgroundColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->warningBackground);
    return QColor(m_isDarkMode ? "#3A2F0A" : "#FFF7E0");
}

QColor ThemeManager::infoBackgroundColor() const {
    return selectedColor();
}

QColor ThemeManager::railHoverColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->railHover);
    return m_isDarkMode ? QColor(255, 255, 255, 25) : QColor(0, 0, 0, 35);
}

QColor ThemeManager::railSelectedColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->railSelected);
    return m_isDarkMode ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 60);
}

QColor ThemeManager::timestampColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->timestamp);
    return m_isDarkMode ? QColor(255, 255, 255, 25) : QColor(0, 0, 0, 50);
}

QColor ThemeManager::reactionBackgroundColor() const {
    return cardBackgroundColor();
}

QColor ThemeManager::uiAccentColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->uiAccent);
    return accentColor();
}

QColor ThemeManager::activenessColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->activeness);
    return accentColor();
}

QColor ThemeManager::uiLinkColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->uiLink);
    const QColor l = systemPaletteColor(QPalette::Link);
    const QColor candidate = l.isValid() ? l : accentColor();
    QColor out = ensureContrast(candidate, surfaceColor(), 4.5, m_isDarkMode);
    if (contrastRatio(out, cardBackgroundColor()) < 4.5) {
        out = ensureContrast(out, cardBackgroundColor(), 4.5, m_isDarkMode);
    }
    return out;
}

QColor ThemeManager::reactionSurfaceColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->reactionSurface);
    QColor b = systemPaletteColor(QPalette::Base);
    return b.isValid() ? b : (m_isDarkMode ? QColor("#1D2025") : QColor("#FFFFFF"));
}

QColor ThemeManager::inactiveSubtleColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->inactiveSubtle);
    const QColor surf = surfaceColor();
    const QColor raw = systemPaletteColor(QPalette::PlaceholderText);
    const QColor seed = (raw.isValid() && raw.alpha() >= 100) ? raw : (m_isDarkMode ? QColor("#6F7883") : QColor("#8A929B"));
    return ensureContrast(seed, surf, 3.0, m_isDarkMode);
}

QColor ThemeManager::inactiveDisabledColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->inactiveDisabled);
    QColor t = systemPaletteColor(QPalette::WindowText);
    return t.isValid() ? QColor(t.red(), t.green(), t.blue(), 90)
                       : (m_isDarkMode ? QColor("#333333") : QColor("#DBDBDB"));
}

QColor ThemeManager::activeDisabledColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->activeDisabled);
    QColor acc = accentColor();
    return QColor(acc.red(), acc.green(), acc.blue(), m_isDarkMode ? 130 : 150);
}

QColor ThemeManager::dropOverlayColor() const {
    if (const ZaloPalette* p = zaloPalette()) return QColor::fromRgba(p->dropOverlay);
    QColor acc = accentColor();
    return QColor(acc.red(), acc.green(), acc.blue(), m_isDarkMode ? 45 : 28);
}

namespace {

bool isKdeSession() {
    static const bool kde = []() {
        const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
        return desktop.contains(QLatin1String("kde")) || desktop.contains(QLatin1String("plasma"))
               || !qEnvironmentVariableIsEmpty("KDE_FULL_SESSION");
    }();
    return kde;
}

QString stripCssComments(const QString& input) {
    QString out;
    out.reserve(input.size());
    int i = 0;
    const int n = input.size();
    while (i < n) {
        if (i + 1 < n && input[i] == QLatin1Char('/') && input[i + 1] == QLatin1Char('*')) {
            const int end = input.indexOf(QLatin1String("*/"), i + 2);
            if (end < 0) break;
            i = end + 2;
            continue;
        }
        out.append(input[i]);
        ++i;
    }
    return out;
}

int parseCssColorChannel(const QString& token) {
    const QString t = token.trimmed();
    if (t.endsWith(QLatin1Char('%'))) {
        bool ok = false;
        const double pct = t.left(t.size() - 1).trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(pct)) return -1;
        return std::clamp(int(std::lround(pct * 2.55)), 0, 255);
    }
    bool ok = false;
    const double val = t.toDouble(&ok);
    if (!ok || !std::isfinite(val)) return -1;
    return std::clamp(int(std::lround(val)), 0, 255);
}

int parseCssAlpha(const QString& token) {
    const QString t = token.trimmed();
    if (t.endsWith(QLatin1Char('%'))) {
        bool ok = false;
        const double pct = t.left(t.size() - 1).trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(pct)) return -1;
        return std::clamp(int(std::lround(pct * 2.55)), 0, 255);
    }
    bool ok = false;
    const double val = t.toDouble(&ok);
    if (!ok || !std::isfinite(val)) return -1;
    return std::clamp(int(std::lround(val * 255.0)), 0, 255);
}

QColor parseCssColorValue(const QString& rawValue) {
    const QString v = rawValue.trimmed();
    if (v.isEmpty()) return {};
    if (v.startsWith(QLatin1Char('#'))) {
        const QString hex = v.mid(1);
        auto parseHexByte = [](const QString& s, int pos, bool* ok) -> int {
            return s.mid(pos, 2).toInt(ok, 16);
        };
        auto parseHexNibble = [](const QChar ch, bool* ok) -> int {
            const int n = QString(ch).toInt(ok, 16);
            return n * 17;
        };
        if (hex.size() == 3 || hex.size() == 4) {
            bool okR = false, okG = false, okB = false, okA = true;
            const int r = parseHexNibble(hex[0], &okR);
            const int g = parseHexNibble(hex[1], &okG);
            const int b = parseHexNibble(hex[2], &okB);
            const int a = hex.size() == 4 ? parseHexNibble(hex[3], &okA) : 255;
            if (okR && okG && okB && okA) return QColor(r, g, b, a);
            return {};
        }
        if (hex.size() == 6 || hex.size() == 8) {
            bool okR = false, okG = false, okB = false, okA = true;
            const int r = parseHexByte(hex, 0, &okR);
            const int g = parseHexByte(hex, 2, &okG);
            const int b = parseHexByte(hex, 4, &okB);
            const int a = hex.size() == 8 ? parseHexByte(hex, 6, &okA) : 255;
            if (okR && okG && okB && okA) return QColor(r, g, b, a);
            return {};
        }
        return {};
    }

    const QString lower = v.toLower();
    const bool isRgba = lower.startsWith(QLatin1String("rgba("));
    const bool isRgb = lower.startsWith(QLatin1String("rgb("));
    if ((isRgb || isRgba) && v.endsWith(QLatin1Char(')'))) {
        const int open = v.indexOf(QLatin1Char('('));
        const QString inner = v.mid(open + 1, v.size() - open - 2).trimmed();
        QStringList parts;
        QString alphaStr;
        if (inner.contains(QLatin1Char(','))) {
            parts = inner.split(QLatin1Char(','), Qt::SkipEmptyParts);
            if (parts.size() == 4) alphaStr = parts.takeLast();
        } else {
            const int slash = inner.indexOf(QLatin1Char('/'));
            const QString rgbPart = slash >= 0 ? inner.left(slash) : inner;
            if (slash >= 0) alphaStr = inner.mid(slash + 1);
            parts = rgbPart.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        }
        if (parts.size() != 3) return {};
        const int r = parseCssColorChannel(parts[0]);
        const int g = parseCssColorChannel(parts[1]);
        const int b = parseCssColorChannel(parts[2]);
        const int a = alphaStr.isEmpty() ? 255 : parseCssAlpha(alphaStr);
        if (r < 0 || g < 0 || b < 0 || a < 0) return {};
        return QColor(r, g, b, a);
    }
    return {};
}

QColor resolveCssDefineColor(const QHash<QString, QString>& defs, const QString& key) {
    QString val = defs.value(key);
    for (int hop = 0; hop < 4 && val.startsWith(QLatin1Char('@')); ++hop) {
        val = defs.value(val.mid(1).trimmed().toLower());
    }
    return parseCssColorValue(val);
}

QColor firstValidCssColor(const QHash<QString, QString>& defs, std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        const QColor c = resolveCssDefineColor(defs, QString::fromLatin1(k));
        if (c.isValid()) return c;
    }
    return {};
}

QString stripMatchingQuotes(QString val) {
    val = val.trimmed();
    if (val.size() >= 2) {
        const QChar first = val.front();
        const QChar last = val.back();
        if ((first == QLatin1Char('"') && last == QLatin1Char('"'))
            || (first == QLatin1Char('\'') && last == QLatin1Char('\''))) {
            return val.mid(1, val.size() - 2).trimmed();
        }
    }
    return val;
}

QByteArray readBoundedFile(const QString& path, qint64 maxBytes) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.read(maxBytes);
}

QString gtkSettingsIniValue(const QByteArray& content, const QString& targetKey) {
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))
            || line.startsWith(QLatin1Char('['))) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (line.left(eq).trimmed() == targetKey) return stripMatchingQuotes(line.mid(eq + 1));
    }
    return {};
}

QStringList gtkConfigDirs() {
    return {
        QDir::homePath() + QStringLiteral("/.config/gtk-4.0"),
        QDir::homePath() + QStringLiteral("/.config/gtk-3.0")
    };
}

}

void ThemeManager::initSystemThemeDetection() {
    detectGnomeOrPortalTheme();
    detectGtkTheme();
    detectKdeTheme();
    detectSystemAccentColor();

#ifndef ZALOS_PLATFORM_ANDROID
    QDBusConnection::sessionBus().connect(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "SettingChanged",
        this,
        SLOT(onPortalSettingChanged(QString, QString, QDBusVariant))
    );
#endif

    watchKdeGlobals();
    if (m_isGtkEnv && !isKdeSession()) watchGtkConfigs();
}

namespace {

QString kdeGlobalsPath() {
    return QDir::homePath() + QStringLiteral("/.config/kdeglobals");
}

QString kdeValue(const QByteArray& content, const QString& group, const QString& key) {
    QString current;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            current = line.mid(1, line.size() - 2);
            continue;
        }
        if (current != group) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (line.left(eq).trimmed() == key) return line.mid(eq + 1).trimmed();
    }
    return QString();
}

QColor kdeRgb(const QString& value) {
    const QStringList parts = value.split(QLatin1Char(','));
    if (parts.size() < 3) return QColor();
    bool okR = false, okG = false, okB = false;
    const int r = parts[0].trimmed().toInt(&okR);
    const int g = parts[1].trimmed().toInt(&okG);
    const int b = parts[2].trimmed().toInt(&okB);
    if (!okR || !okG || !okB) return QColor();
    return QColor(r, g, b);
}

}

bool ThemeManager::kdeDarkFromGlobals(const QByteArray& content, bool* known) {
    if (known) *known = false;
    const QColor bg = kdeRgb(kdeValue(content, QStringLiteral("Colors:Window"), QStringLiteral("BackgroundNormal")));
    if (bg.isValid()) {
        if (known) *known = true;
        return 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue() < 128.0;
    }
    QString scheme = kdeValue(content, QStringLiteral("General"), QStringLiteral("ColorScheme"));
    if (scheme.isEmpty()) scheme = kdeValue(content, QStringLiteral("KDE"), QStringLiteral("LookAndFeelPackage"));
    if (scheme.isEmpty()) return false;
    if (known) *known = true;
    return scheme.contains(QLatin1String("dark"), Qt::CaseInsensitive);
}

QColor ThemeManager::kdeAccentFromGlobals(const QByteArray& content) {
    const QColor accent = kdeRgb(kdeValue(content, QStringLiteral("General"), QStringLiteral("AccentColor")));
    if (accent.isValid()) return accent;
    return kdeRgb(kdeValue(content, QStringLiteral("Colors:Selection"), QStringLiteral("BackgroundNormal")));
}

void ThemeManager::watchKdeGlobals() {
    const QString path = kdeGlobalsPath();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QFile::exists(path) && !QDir(dir).exists()) return;
    if (!m_kdeWatcher) {
        m_kdeWatcher = new QFileSystemWatcher(this);
        m_kdeDebounce.setSingleShot(true);
        m_kdeDebounce.setInterval(150);
        connect(&m_kdeDebounce, &QTimer::timeout, this, [this]() {
            const QString file = kdeGlobalsPath();
            if (QFile::exists(file) && !m_kdeWatcher->files().contains(file)) m_kdeWatcher->addPath(file);
            detectKdeTheme();
            detectSystemAccentColor();
            detectSystemFont();
        });
        connect(m_kdeWatcher, &QFileSystemWatcher::fileChanged, &m_kdeDebounce, qOverload<>(&QTimer::start));
        connect(m_kdeWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
            const QString file = kdeGlobalsPath();
            if (QFile::exists(file) && !m_kdeWatcher->files().contains(file)) m_kdeDebounce.start();
        });
    }
    if (QFile::exists(path)) m_kdeWatcher->addPath(path);
    if (QDir(dir).exists()) m_kdeWatcher->addPath(dir);
}

void ThemeManager::applySystemAccentColor(const QColor& detectedAccent) {
    QColor next = detectedAccent;
    bool fromGtkCss = false;
    if (!next.isValid() && (m_isGtkEnv || m_gtkCssRoles.valid) && !isKdeSession() && m_gtkCssAccent.isValid()) {
        next = m_gtkCssAccent;
        fromGtkCss = true;
    }
    if (!next.isValid()) {
        QFile kdeGlobals(kdeGlobalsPath());
        if (kdeGlobals.open(QIODevice::ReadOnly)) next = kdeAccentFromGlobals(kdeGlobals.readAll());
    }
    if (!next.isValid()) {
        QColor highlight = m_systemPalette.color(QPalette::Highlight);
        if (highlight.isValid() && highlight != Qt::black && highlight != Qt::white) {
            next = highlight;
        }
    }
    if (next.isValid()) {
        m_accentFromGtkCss = fromGtkCss;
        if (next != m_systemAccentColor) {
            m_systemAccentColor = next;
            emit systemAccentColorChanged(m_systemAccentColor);
            if (m_themeMode == 2) {
                emit themeColorsChanged();
            }
        }
    } else if (m_accentFromGtkCss) {
        m_accentFromGtkCss = false;
        if (m_systemAccentColor.isValid()) {
            m_systemAccentColor = QColor();
            emit systemAccentColorChanged(m_systemAccentColor);
            if (m_themeMode == 2) {
                emit themeColorsChanged();
            }
        }
    }
}

namespace {

QVariant unwrapDbusVariant(QVariant v) {
#ifndef ZALOS_PLATFORM_ANDROID
    for (int i = 0; i < 4 && v.canConvert<QDBusVariant>(); ++i) {
        v = v.value<QDBusVariant>().variant();
    }
#endif
    return v;
}

}

bool ThemeManager::gtkDarkFromSettingsIni(const QByteArray& content, bool* known) {
    if (known) *known = false;
    bool hasSetting = false;
    bool preferDark = false;
    bool hasPreferDark = false;
    bool themeDark = false;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))
            || line.startsWith(QLatin1Char('['))) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = stripMatchingQuotes(line.mid(eq + 1)).toLower();
        if (key == QLatin1String("gtk-application-prefer-dark-theme")) {
            hasSetting = true;
            hasPreferDark = true;
            preferDark = (val == QLatin1String("1") || val == QLatin1String("true") || val == QLatin1String("yes"));
        } else if (key == QLatin1String("gtk-theme-name")) {
            hasSetting = true;
            themeDark = val.contains(QLatin1String("dark"));
        }
    }
    if (!hasSetting) return false;
    if (known) *known = true;
    return (hasPreferDark && preferDark) || themeDark;
}

bool ThemeManager::portalColorSchemeFromVariant(const QVariant& raw, bool* known) {
    if (known) *known = false;
    const QVariant v = unwrapDbusVariant(raw);
    if (v.typeId() == QMetaType::QString) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty()) return false;
        if (s.contains(QLatin1String("dark"), Qt::CaseInsensitive)) {
            if (known) *known = true;
            return true;
        }
        if (s.compare(QLatin1String("default"), Qt::CaseInsensitive) == 0
            || s.contains(QLatin1String("light"), Qt::CaseInsensitive)) {
            if (known) *known = true;
            return false;
        }
        return false;
    }
    bool ok = false;
    const uint value = v.toUInt(&ok);
    if (!ok) return false;
    if (value == 1) {
        if (known) *known = true;
        return true;
    }
    if (value == 2) {
        if (known) *known = true;
        return false;
    }
    return false;
}

QColor ThemeManager::portalAccentFromVariant(const QVariant& raw) {
#ifndef ZALOS_PLATFORM_ANDROID

    auto colorFromRgb = [](double r, double g, double b) -> QColor {
        if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) return QColor();
        if (r < 0.0 || r > 1.0 || g < 0.0 || g > 1.0 || b < 0.0 || b > 1.0) return QColor();
        return QColor::fromRgbF(r, g, b);
    };
    const QVariant v = unwrapDbusVariant(raw);
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() != QDBusArgument::StructureType) return QColor();
        double r = -1.0, g = -1.0, b = -1.0;
        arg.beginStructure();
        arg >> r >> g >> b;
        arg.endStructure();
        return colorFromRgb(r, g, b);
    }
    if (v.typeId() == QMetaType::QVariantList) {
        const QVariantList list = v.toList();
        if (list.size() < 3) return QColor();
        bool okR = false, okG = false, okB = false;
        const double r = list.at(0).toDouble(&okR);
        const double g = list.at(1).toDouble(&okG);
        const double b = list.at(2).toDouble(&okB);
        if (!okR || !okG || !okB) return QColor();
        return colorFromRgb(r, g, b);
    }
    return QColor();

#else
    Q_UNUSED(raw)
    return QColor();
#endif
}


void ThemeManager::detectSystemAccentColor() {
#ifndef ZALOS_PLATFORM_ANDROID

    if (!m_systemAccentColor.isValid()) {
        applySystemAccentColor(QColor());
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.freedesktop.appearance" << "accent-color";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher]() {
        watcher->deleteLater();
        if (!self) return;
        QColor detectedAccent;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isValid()) {
            detectedAccent = portalAccentFromVariant(reply.value().variant());
        }
        if (detectedAccent.isValid()) {
            AppSettings::setValue("appearance/cachedAccentColor", detectedAccent.name());
            self->applySystemAccentColor(detectedAccent);
        } else {
            self->applySystemAccentColor(QColor());
        }
    });

#else
    if (!m_systemAccentColor.isValid()) applySystemAccentColor(QColor());
#endif
}


void ThemeManager::detectKdeTheme() {
    QFile file(kdeGlobalsPath());
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray raw = file.readAll();
    bool known = false;
    const bool dark = kdeDarkFromGlobals(raw, &known);
    const QColor winBg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Window"), QStringLiteral("BackgroundNormal")));
    const QColor winFg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Window"), QStringLiteral("ForegroundNormal")));
    const QColor viewBg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("BackgroundNormal")));
    const QColor viewAlt = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("BackgroundAlternate")));
    const QColor viewMuted = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("ForegroundInactive")));
    const QColor btnBg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Button"), QStringLiteral("BackgroundNormal")));
    const QColor btnFg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Button"), QStringLiteral("ForegroundNormal")));
    const QColor btnMuted = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Button"), QStringLiteral("ForegroundInactive")));
    if (winBg.isValid()) m_systemPalette.setColor(QPalette::Window, winBg);
    if (winFg.isValid()) m_systemPalette.setColor(QPalette::WindowText, winFg);
    if (viewBg.isValid()) m_systemPalette.setColor(QPalette::Base, viewBg);
    if (viewAlt.isValid()) m_systemPalette.setColor(QPalette::AlternateBase, viewAlt);
    if (viewMuted.isValid()) m_systemPalette.setColor(QPalette::PlaceholderText, viewMuted);
    if (btnBg.isValid()) m_systemPalette.setColor(QPalette::Button, btnBg);
    if (btnFg.isValid()) m_systemPalette.setColor(QPalette::ButtonText, btnFg);
    if (btnMuted.isValid()) m_systemPalette.setColor(QPalette::Disabled, QPalette::ButtonText, btnMuted);
    if (winBg.isValid() || winFg.isValid() || viewBg.isValid() || viewAlt.isValid() || viewMuted.isValid()
        || btnBg.isValid() || btnFg.isValid() || btnMuted.isValid()) {
        m_hasExplicitSystemPalette = true;
    }
    if (known) {
        m_systemIsDark = dark;
        AppSettings::setValue("appearance/cachedSystemDark", m_systemIsDark);
        if (m_themeMode == 2) setDarkMode(m_systemIsDark);
    }
    if (m_themeMode == 2) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
    refreshSystemPreview();
}

void ThemeManager::applyPortalDarkMode(bool dark) {
    m_systemIsDark = dark;
    AppSettings::setValue("appearance/cachedSystemDark", m_systemIsDark);
    if (m_themeMode == 2) setDarkMode(m_systemIsDark);
    refreshSystemPreview();
}

bool ThemeManager::fallbackLocalDarkMode() {
    const QString gtkTheme = qEnvironmentVariable("GTK_THEME");
    if (!gtkTheme.isEmpty()) {
        applyPortalDarkMode(gtkTheme.contains("dark", Qt::CaseInsensitive));
        return true;
    }
    const QStringList gtkFiles{
        QDir::homePath() + QStringLiteral("/.config/gtk-4.0/settings.ini"),
        QDir::homePath() + QStringLiteral("/.config/gtk-3.0/settings.ini")
    };
    for (const QString& path : gtkFiles) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        bool known = false;
        const bool dark = gtkDarkFromSettingsIni(file.readAll(), &known);
        if (known) {
            applyPortalDarkMode(dark);
            return true;
        }
    }
    QFile kdeFile(kdeGlobalsPath());
    if (kdeFile.open(QIODevice::ReadOnly)) {
        bool known = false;
        const bool dark = kdeDarkFromGlobals(kdeFile.readAll(), &known);
        if (known) {
            applyPortalDarkMode(dark);
            return true;
        }
    }
    return false;
}

void ThemeManager::detectGnomeOrPortalTheme() {
#ifndef ZALOS_PLATFORM_ANDROID

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.freedesktop.appearance" << "color-scheme";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher]() {
        watcher->deleteLater();
        if (!self) return;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        const bool portalReplied = reply.isValid();
        if (portalReplied) {
            bool known = false;
            const bool dark = portalColorSchemeFromVariant(reply.value().variant(), &known);
            if (known) {
                self->applyPortalDarkMode(dark);
                return;
            }
        }

        QDBusMessage gnomePortalMsg = QDBusMessage::createMethodCall(
            "org.freedesktop.portal.Desktop",
            "/org/freedesktop/portal/desktop",
            "org.freedesktop.portal.Settings",
            "Read"
        );
        gnomePortalMsg << "org.gnome.desktop.interface" << "color-scheme";

        QDBusPendingCall gnomePending = QDBusConnection::sessionBus().asyncCall(gnomePortalMsg, 3000);
        auto* gnomeWatcher = new QDBusPendingCallWatcher(gnomePending, self);
        connect(gnomeWatcher, &QDBusPendingCallWatcher::finished, self, [self, gnomeWatcher, portalReplied]() {
            gnomeWatcher->deleteLater();
            if (!self) return;
            QDBusPendingReply<QDBusVariant> gnomeReply = *gnomeWatcher;
            if (gnomeReply.isValid()) {
                bool known = false;
                const bool dark = portalColorSchemeFromVariant(gnomeReply.value().variant(), &known);
                if (known) {
                    self->applyPortalDarkMode(dark);
                    return;
                }
            }
            if (!self->fallbackLocalDarkMode() && portalReplied) {
                self->applyPortalDarkMode(false);
            }
        });
    });

#else
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) applyPortalDarkMode(scheme == Qt::ColorScheme::Dark);
#endif
}


QString ThemeManager::familyFromFontSpec(const QString& spec) {
    QString s = spec.trimmed();
    if (s.contains(',')) s = s.section(',', 0, 0).trimmed();
    QStringList words = s.split(' ', Qt::SkipEmptyParts);
    if (!words.isEmpty()) {
        QString sizeToken = words.last();
        if (sizeToken.endsWith(QLatin1String("pt"), Qt::CaseInsensitive)
            || sizeToken.endsWith(QLatin1String("px"), Qt::CaseInsensitive)) {
            sizeToken.chop(2);
        }
        bool sizeOk = false;
        sizeToken.toDouble(&sizeOk);
        if (sizeOk) words.removeLast();
    }
    static const QStringList kStyleWords{
        "thin", "hairline", "extralight", "ultralight", "light", "semilight", "book", "regular", "normal", "medium",
        "semibold", "demibold", "bold", "extrabold", "ultrabold", "heavy", "black", "italic", "oblique",
        "condensed", "semicondensed", "extracondensed", "expanded"};
    while (words.size() > 1 && kStyleWords.contains(words.last().toLower())) words.removeLast();
    return words.join(' ');
}

namespace {

QString readKdeFontSpec() {
    QFile kdeGlobals(kdeGlobalsPath());
    if (!kdeGlobals.open(QIODevice::ReadOnly)) return QString();
    return kdeValue(kdeGlobals.readAll(), QStringLiteral("General"), QStringLiteral("font"));
}

QString readGtkIniValue(const QString& key) {
    for (const QString& dir : gtkConfigDirs()) {
        const QByteArray raw = readBoundedFile(dir + QStringLiteral("/settings.ini"), 64 * 1024);
        if (raw.isEmpty()) continue;
        const QString val = gtkSettingsIniValue(raw, key);
        if (!val.isEmpty()) return val;
    }
    return {};
}

QString pickUiFont(const QStringList& specs) {
    const QString chosen = ThemeManager::chooseUiFont(specs, &ThemeManager::isUsableUiFamily,
                                                      ThemeManager::fallbackUiFamily());
    const QString installed = ThemeManager::installedFamilyName(chosen);
    return installed.isEmpty() ? chosen : installed;
}

}

ThemeManager::GtkCssColors ThemeManager::gtkColorsFromCss(const QByteArray& content) {
    GtkCssColors out;
    if (content.isEmpty()) return out;
    const QString clean = stripCssComments(QString::fromUtf8(content));
    QHash<QString, QString> defs;
    static const QRegularExpression kDefineRe(
        QStringLiteral("@define-color\\s+([A-Za-z0-9_-]+)\\s+([^;]+);"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator it = kDefineRe.globalMatch(clean);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        defs.insert(m.captured(1).trimmed().toLower(), m.captured(2).trimmed());
    }
    if (defs.isEmpty()) return out;

    auto sanitizeSurface = [](QColor c) -> QColor {
        if (!c.isValid() || c.alpha() < 128) return {};
        c.setAlpha(255);
        return c;
    };

    out.windowBg = sanitizeSurface(firstValidCssColor(defs, {"window_bg_color", "theme_bg_color"}));
    out.viewBg = sanitizeSurface(firstValidCssColor(defs, {"view_bg_color", "theme_base_color"}));
    out.headerbarBg = sanitizeSurface(firstValidCssColor(defs, {"headerbar_bg_color"}));

    const QColor backdrop = out.windowBg.isValid() ? out.windowBg : out.headerbarBg;
    out.windowFg = firstValidCssColor(defs, {"window_fg_color", "theme_fg_color"});
    if (out.windowFg.isValid()) {
        if (out.windowFg.alpha() < 255) {
            if (backdrop.isValid()) out.windowFg = compositeOver(out.windowFg, backdrop);
            else if (out.windowFg.alpha() < 128) out.windowFg = QColor();
            else out.windowFg.setAlpha(255);
        }
    }

    out.cardBg = firstValidCssColor(defs, {"card_bg_color"});
    if (out.cardBg.isValid() && out.cardBg.alpha() < 255) {
        if (out.cardBg.alpha() >= 16 && backdrop.isValid()) {
            out.cardBg = compositeOver(out.cardBg, backdrop);
        } else if (out.cardBg.alpha() >= 128) {
            out.cardBg.setAlpha(255);
        } else {
            out.cardBg = QColor();
        }
    }

    out.accentBg = sanitizeSurface(firstValidCssColor(defs, {"accent_bg_color", "accent_color", "theme_selected_bg_color"}));
    if (out.accentBg.isValid()) {
        const double l = oklabLightness(out.accentBg);
        if (l < 0.15 || l > 0.92) out.accentBg = QColor();
    }
    return out;
}

QString ThemeManager::gtkFontFromSettingsIni(const QByteArray& content) {
    return gtkSettingsIniValue(content, QStringLiteral("gtk-font-name"));
}

QString ThemeManager::gtkDecorationLayoutFromSettingsIni(const QByteArray& content) {
    return gtkSettingsIniValue(content, QStringLiteral("gtk-decoration-layout"));
}

ThemeManager::WindowButtonLayout ThemeManager::parseWindowButtonLayout(const QString& spec) {
    WindowButtonLayout def;
    def.right = {QStringLiteral("minimize"), QStringLiteral("maximize"), QStringLiteral("close")};
    const QString trimmed = spec.trimmed().toLower();
    if (trimmed.isEmpty()) return def;

    const int colon = trimmed.indexOf(QLatin1Char(':'));
    const QString leftStr = colon >= 0 ? trimmed.left(colon) : trimmed;
    const QString rightStr = colon >= 0 ? trimmed.mid(colon + 1) : QString();

    QSet<QString> seen;
    auto parseSide = [&seen](const QString& side) -> QStringList {
        QStringList out;
        for (const QString& raw : side.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QString tok = raw.trimmed();
            if ((tok == QLatin1String("minimize") || tok == QLatin1String("maximize") || tok == QLatin1String("close"))
                && !seen.contains(tok)) {
                seen.insert(tok);
                out << tok;
            }
        }
        return out;
    };

    WindowButtonLayout parsed;
    parsed.left = parseSide(leftStr);
    parsed.right = parseSide(rightStr);
    if (parsed.left.isEmpty() && parsed.right.isEmpty()) return def;
    return parsed;
}

void ThemeManager::applyGtkCssColors(const GtkCssColors& colors) {
    m_gtkCssRoles = {};
    m_gtkCssAccent = colors.accentBg;

    const QColor win = colors.windowBg.isValid() ? colors.windowBg : colors.headerbarBg;
    if (win.isValid()) {
        m_gtkCssRoles.window = win;
        m_gtkCssRoles.windowText = colors.windowFg;
        m_gtkCssRoles.base = colors.viewBg.isValid() ? colors.viewBg : win;
        m_gtkCssRoles.alternateBase = colors.cardBg.isValid()
                                          ? colors.cardBg
                                          : (colors.headerbarBg.isValid() && colors.headerbarBg != win
                                                 ? colors.headerbarBg
                                                 : QColor());
        m_gtkCssRoles.dark = 0.299 * win.red() + 0.587 * win.green() + 0.114 * win.blue() < 128.0;
        m_gtkCssRoles.valid = true;
    }

    if (!colors.accentBg.isValid() && m_accentFromGtkCss) {
        m_accentFromGtkCss = false;
        if (m_systemAccentColor.isValid()) {
            m_systemAccentColor = QColor();
            emit systemAccentColorChanged(m_systemAccentColor);
        }
    }

    if (m_themeMode == 2) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
    refreshSystemPreview();
}

void ThemeManager::detectGtkTheme() {
    if (!m_isGtkEnv || isKdeSession()) return;
    GtkCssColors merged;
    for (const QString& dir : gtkConfigDirs()) {
        const QByteArray raw = readBoundedFile(dir + QStringLiteral("/gtk.css"), 256 * 1024);
        if (raw.isEmpty()) continue;
        const GtkCssColors parsed = gtkColorsFromCss(raw);
        if (!merged.windowBg.isValid() && parsed.windowBg.isValid()) merged.windowBg = parsed.windowBg;
        if (!merged.windowFg.isValid() && parsed.windowFg.isValid()) merged.windowFg = parsed.windowFg;
        if (!merged.viewBg.isValid() && parsed.viewBg.isValid()) merged.viewBg = parsed.viewBg;
        if (!merged.cardBg.isValid() && parsed.cardBg.isValid()) merged.cardBg = parsed.cardBg;
        if (!merged.headerbarBg.isValid() && parsed.headerbarBg.isValid()) merged.headerbarBg = parsed.headerbarBg;
        if (!merged.accentBg.isValid() && parsed.accentBg.isValid()) merged.accentBg = parsed.accentBg;
    }
    applyGtkCssColors(merged);
}

void ThemeManager::watchGtkConfigs() {
    const QStringList dirs = gtkConfigDirs();
    QStringList watchPaths;
    for (const QString& dir : dirs) {
        if (QDir(dir).exists()) watchPaths << dir;
        for (const QString& name : {QStringLiteral("/settings.ini"), QStringLiteral("/gtk.css")}) {
            const QString filePath = dir + name;
            if (QFile::exists(filePath)) watchPaths << filePath;
        }
    }
    if (watchPaths.isEmpty()) return;
    if (!m_gtkWatcher) {
        m_gtkWatcher = new QFileSystemWatcher(this);
        m_gtkDebounce.setSingleShot(true);
        m_gtkDebounce.setInterval(150);
        connect(&m_gtkDebounce, &QTimer::timeout, this, [this]() {
            for (const QString& dir : gtkConfigDirs()) {
                for (const QString& name : {QStringLiteral("/settings.ini"), QStringLiteral("/gtk.css")}) {
                    const QString filePath = dir + name;
                    if (QFile::exists(filePath) && !m_gtkWatcher->files().contains(filePath)) {
                        m_gtkWatcher->addPath(filePath);
                    }
                }
            }
            detectGtkTheme();
            detectGnomeOrPortalTheme();
            detectSystemAccentColor();
            detectSystemFont();
            detectWindowButtonLayout();
        });
        connect(m_gtkWatcher, &QFileSystemWatcher::fileChanged, &m_gtkDebounce, qOverload<>(&QTimer::start));
        connect(m_gtkWatcher, &QFileSystemWatcher::directoryChanged, &m_gtkDebounce, qOverload<>(&QTimer::start));
    }
    m_gtkWatcher->addPaths(watchPaths);
}

void ThemeManager::applyWindowButtonLayout(const QString& spec, bool persist) {
    const WindowButtonLayout layout = parseWindowButtonLayout(spec);
    if (persist && !spec.trimmed().isEmpty()) {
        AppSettings::setValue(QStringLiteral("appearance/cachedButtonLayout"), spec.trimmed());
    }
    if (m_titleBarLeftButtons != layout.left || m_titleBarRightButtons != layout.right) {
        m_titleBarLeftButtons = layout.left;
        m_titleBarRightButtons = layout.right;
        emit windowButtonLayoutChanged();
    }
}

void ThemeManager::detectWindowButtonLayout() {
#ifndef ZALOS_PLATFORM_ANDROID

    if (isKdeSession()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.gnome.desktop.wm.preferences" << "button-layout";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher]() {
        watcher->deleteLater();
        if (!self) return;
        QString spec;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isValid()) {
            spec = unwrapDbusVariant(reply.value().variant()).toString().trimmed();
        }
        if (spec.isEmpty()) {
            spec = readGtkIniValue(QStringLiteral("gtk-decoration-layout"));
        }
        if (!spec.isEmpty()) {
            self->applyWindowButtonLayout(spec, true);
        } else {
            AppSettings::removeKey(QStringLiteral("appearance/cachedButtonLayout"));
            self->applyWindowButtonLayout(QString(), false);
        }
    });

#else

#endif
}


QString ThemeManager::resolveFontSpecForTesting(const QString& spec) {
    return pickUiFont({spec});
}

void ThemeManager::setGtkCssForTesting(const QByteArray& css) {
    applyGtkCssColors(gtkColorsFromCss(css));
    applySystemAccentColor(QColor());
}

void ThemeManager::setWindowButtonLayoutForTesting(const QString& spec) {
    applyWindowButtonLayout(spec, false);
}

void ThemeManager::applyDetectedFont(const QString& family) {
    if (family.isEmpty()) return;
    AppSettings::Scope settings;
    if (isUsableUiFamily(family)) settings.setValue("appearance/cachedDesktopFont", family);
    else settings.remove("appearance/cachedDesktopFont");
    if (m_desktopFontFamily != family) {
        m_desktopFontFamily = family;
        emit desktopFontFamilyChanged();
    }
    if (followsDesktopFont()) setSystemFontFamily(family);
}

void ThemeManager::applyFontChoice() {
    QString family;
    if (followsDesktopFont()) family = m_desktopFontFamily;
    else if (!m_fontChoice.isEmpty() && isUsableUiFamily(m_fontChoice)) family = installedFamilyName(m_fontChoice);
    if (family.isEmpty()) family = fallbackUiFamily();
    setSystemFontFamily(family);
}

void ThemeManager::setFontChoice(const QString& choice) {
    const QString value = choice.trimmed();
    if (value == m_fontChoice) return;
    m_fontChoice = value;
    AppSettings::Scope settings;
    if (value.isEmpty()) settings.remove("appearance/fontFamily");
    else settings.setValue("appearance/fontFamily", value);
    emit fontChoiceChanged();
    applyFontChoice();
}

QString ThemeManager::baseFontFamily(const QString& family, const QStringList& installed) {
    static const QSet<QString> kVariantWords{
        "thin", "hairline", "extralight", "ultralight", "light", "semilight", "demilight", "book", "regular",
        "normal", "medium", "semibold", "demibold", "bold", "extrabold", "ultrabold", "heavy", "black",
        "extrablack", "ultrablack", "condensed", "semicondensed", "extracondensed", "ultracondensed", "narrow",
        "expanded", "semiexpanded", "extraexpanded", "wide", "extra", "ultra", "semi", "demi"};
    QStringList words = family.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString base = family;
    while (words.size() > 1 && kVariantWords.contains(words.last().toLower())) {
        words.removeLast();
        const QString candidate = words.join(QLatin1Char(' '));
        if (installed.contains(candidate, Qt::CaseInsensitive)) base = candidate;
    }
    return base;
}

QStringList ThemeManager::availableFontFamilies() {
    if (!m_availableFontFamilies.isEmpty()) return m_availableFontFamilies;
    const QString defaultFamily = fallbackUiFamily();
    QStringList installed;
    for (const QString& entry : QFontDatabase::families()) {
        if (QFontDatabase::isPrivateFamily(entry)) continue;
        QString name = entry;
        const int bracket = name.indexOf(QLatin1String(" ["));
        if (bracket > 0) name.truncate(bracket);
        if (!name.startsWith(QLatin1Char('.')) && !installed.contains(name, Qt::CaseInsensitive)) installed << name;
    }
    static const QSet<QString> kGenericAliases{"sans", "sans serif", "sans-serif", "serif", "monospace", "mono",
                                               "system-ui", "cursive", "fantasy", "emoji", "math"};
    QStringList out;
    for (const QString& name : installed) {
        if (name.compare(defaultFamily, Qt::CaseInsensitive) == 0 || kGenericAliases.contains(name.toLower())) continue;
        if (baseFontFamily(name, installed).compare(name, Qt::CaseInsensitive) != 0) continue;
        if (isEmojiOrSymbolFamily(name)) continue;
        const QList<QFontDatabase::WritingSystem> systems = QFontDatabase::writingSystems(name);
        if (!systems.contains(QFontDatabase::Vietnamese)) {
            if (!systems.contains(QFontDatabase::Latin)) continue;
            const bool cjk = systems.contains(QFontDatabase::SimplifiedChinese)
                             || systems.contains(QFontDatabase::TraditionalChinese)
                             || systems.contains(QFontDatabase::Japanese) || systems.contains(QFontDatabase::Korean);
            if (cjk || !isUsableUiFamily(name)) continue;
        }
        out << name;
    }
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    m_availableFontFamilies = out;
    return m_availableFontFamilies;
}

void ThemeManager::detectSystemFont() {
#ifndef ZALOS_PLATFORM_ANDROID

    const QString kdeSpec = readKdeFontSpec();
    if (isKdeSession()) {
        applyDetectedFont(pickUiFont({kdeSpec}));
        return;
    }
    const QString gtkSpec = readGtkIniValue(QStringLiteral("gtk-font-name"));
    if (m_desktopFontFamily.isEmpty() || !isUsableUiFamily(m_desktopFontFamily)) {
        applyDetectedFont(pickUiFont({gtkSpec, kdeSpec}));
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.gnome.desktop.interface" << "font-name";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher, gtkSpec, kdeSpec]() {
        watcher->deleteLater();
        if (!self) return;
        QString portalSpec;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isValid()) portalSpec = unwrapDbusVariant(reply.value().variant()).toString();
        self->applyDetectedFont(pickUiFont({portalSpec, gtkSpec, kdeSpec}));
    });

#else

#endif
}


void ThemeManager::onPortalSettingChanged(const QString& ns, const QString& key) {
#ifndef ZALOS_PLATFORM_ANDROID

    onPortalSettingChanged(ns, key, QDBusVariant());

#else
    Q_UNUSED(ns)
    Q_UNUSED(key)
#endif
}


#ifndef ZALOS_PLATFORM_ANDROID
void ThemeManager::onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value) {
    const QVariant raw = value.variant();
    if (key == QLatin1String("color-scheme")) {
        if (raw.isValid()) {
            bool known = false;
            const bool dark = portalColorSchemeFromVariant(raw, &known);
            if (known) {
                applyPortalDarkMode(dark);
                return;
            }
        }
        detectGnomeOrPortalTheme();
    } else if (key == QLatin1String("accent-color")) {
        if (raw.isValid()) {
            const QColor detectedAccent = portalAccentFromVariant(raw);
            if (detectedAccent.isValid()) {
                AppSettings::setValue("appearance/cachedAccentColor", detectedAccent.name());
                applySystemAccentColor(detectedAccent);
                return;
            }
        }
        detectSystemAccentColor();
    } else if (key == QLatin1String("font-name")) {
        if (raw.isValid() && !isKdeSession()) {
            const QString spec = unwrapDbusVariant(raw).toString();
            applyDetectedFont(pickUiFont({spec, readGtkIniValue(QStringLiteral("gtk-font-name"))}));
            return;
        }
        detectSystemFont();
    } else if (key == QLatin1String("button-layout")) {
        if (raw.isValid()) {
            const QString spec = unwrapDbusVariant(raw).toString().trimmed();
            if (!spec.isEmpty()) {
                applyWindowButtonLayout(spec, true);
                return;
            }
        }
        detectWindowButtonLayout();
    } else if (ns == QLatin1String("org.freedesktop.appearance")) {
        detectGnomeOrPortalTheme();
        detectSystemAccentColor();
    } else if (ns == QLatin1String("org.gnome.desktop.interface")) {
        detectGnomeOrPortalTheme();
        detectSystemFont();
    } else if (ns == QLatin1String("org.gnome.desktop.wm.preferences")) {
        detectWindowButtonLayout();
    }
}#endif
#else

#endif


}
