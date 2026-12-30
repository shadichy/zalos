#include "theme_manager.h"
#include "theme_manager_p.h"
#include "base/app_settings.h"
#include "window_frame.h"

#include <QGuiApplication>
#include <QFont>
#include <QPalette>
#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace Zalos::Core::Platform {

using ThemeDetail::isKdeSession;

ThemeManager::ThemeManager(QObject* parent)
    : QObject(parent) {
    s_instance = this;
    QObject::connect(this, &QObject::destroyed, [](QObject* gone) {
        if (static_cast<QObject*>(s_instance) == gone) s_instance = nullptr;
    });
    AppSettings::Scope settings;
    m_themeMode = settings.value("appearance/themeMode", 2).toInt();
    m_lightVariant = normalizeLightVariant(settings.value("appearance/lightVariant", LightStandard).toInt());
    m_darkVariant = normalizeDarkVariant(settings.value("appearance/darkVariant", DarkStandard).toInt());
    m_accentPreset = normalizeAccentPreset(settings.value("appearance/accentPreset", QStringLiteral("blue")).toString());
    const QColor storedCustom(settings.value("appearance/customAccent", QStringLiteral("#0068FF")).toString());
    if (storedCustom.isValid()) m_customAccent = QColor(storedCustom.rgb());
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
    const bool kdeSession = isKdeSession();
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
    refreshThemeTokens();
    refreshPreviewColors();
    connect(this, &ThemeManager::systemAccentColorChanged, this, &ThemeManager::refreshSystemPreview);
    connect(this, &ThemeManager::themeVariantChanged, this, &ThemeManager::refreshPreviewColors);
    connect(this, &ThemeManager::accentPresetChanged, this, &ThemeManager::refreshPreviewColors);
    refreshAccentAdjusted();
    connect(this, &ThemeManager::accentPresetChanged, this, &ThemeManager::refreshAccentAdjusted);
    connect(this, &ThemeManager::themeColorsChanged, this, &ThemeManager::refreshAccentAdjusted);
    connect(this, &ThemeManager::themeColorsChanged, this, &ThemeManager::lookChanged);
    connect(this, &ThemeManager::systemFontFamilyChanged, this, &ThemeManager::lookChanged);
    connect(this, &ThemeManager::uiScaleChanged, this, &ThemeManager::lookChanged);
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
        detectKdeTheme();
        detectSystemAccentColor();
        setDarkMode(m_systemIsDark);
    }
    syncApplicationPalette();
    notifyThemeColorsChanged();
}

int ThemeManager::normalizeLightVariant(int variant) {
    return variant >= 0 && variant <= 3 ? variant : 0;
}

int ThemeManager::normalizeDarkVariant(int variant) {
    return variant >= 0 && variant <= 3 ? variant : 0;
}

QString ThemeManager::normalizeAccentPreset(const QString& preset) {
    const QString p = preset.trimmed().toLower();
    if (p == QLatin1String("custom") || p == QLatin1String("sky") || p == QLatin1String("indigo") || p == QLatin1String("teal")
        || p == QLatin1String("emerald") || p == QLatin1String("amber") || p == QLatin1String("orange")
        || p == QLatin1String("rose") || p == QLatin1String("pink") || p == QLatin1String("violet")
        || p == QLatin1String("brown") || p == QLatin1String("gray")) {
        return p;
    }
    return QStringLiteral("blue");
}

void ThemeManager::setLightVariant(int variant) {
    if (variant != normalizeLightVariant(variant) || variant == m_lightVariant) return;
    m_lightVariant = variant;
    AppSettings::Scope().setValue("appearance/lightVariant", m_lightVariant);
    emit themeVariantChanged();
    if (m_themeMode == ZaloLight) {
        syncApplicationPalette();
        notifyThemeColorsChanged();
    }
}

void ThemeManager::setDarkVariant(int variant) {
    if (variant != normalizeDarkVariant(variant) || variant == m_darkVariant) return;
    m_darkVariant = variant;
    AppSettings::Scope().setValue("appearance/darkVariant", m_darkVariant);
    emit themeVariantChanged();
    if (m_themeMode == ZaloDark) {
        syncApplicationPalette();
        notifyThemeColorsChanged();
    }
}

void ThemeManager::setAccentPreset(const QString& preset) {
    const QString next = normalizeAccentPreset(preset);
    if (next == m_accentPreset) return;
    m_accentPreset = next;
    AppSettings::Scope().setValue("appearance/accentPreset", m_accentPreset);
    emit accentPresetChanged();
    if (m_themeMode == ZaloLight || m_themeMode == ZaloDark) {
        syncApplicationPalette();
        notifyThemeColorsChanged();
    }
}

bool ThemeManager::setCustomAccent(const QString& hex) {
    const QColor next(hex.trimmed());
    if (!next.isValid()) return false;
    m_customAccent = QColor(next.rgb());
    AppSettings::Scope().setValue("appearance/customAccent", customAccentHex());
    if (m_accentPreset == QLatin1String("custom")) {
        emit accentPresetChanged();
        if (m_themeMode == ZaloLight || m_themeMode == ZaloDark) {
            syncApplicationPalette();
            notifyThemeColorsChanged();
        }
        return true;
    }
    setAccentPreset(QStringLiteral("custom"));
    return true;
}

QString ThemeManager::hexFromHsv(qreal h, qreal s, qreal v) const {
    return QColor::fromHsvF(std::clamp(h, 0.0, 1.0), std::clamp(s, 0.0, 1.0), std::clamp(v, 0.0, 1.0)).name(QColor::HexRgb);
}

qreal ThemeManager::hueOfHex(const QString& hex) const {
    return std::max<qreal>(0.0, static_cast<qreal>(QColor(hex).hsvHueF()));
}

qreal ThemeManager::saturationOfHex(const QString& hex) const {
    return std::max<qreal>(0.0, static_cast<qreal>(QColor(hex).hsvSaturationF()));
}

qreal ThemeManager::valueOfHex(const QString& hex) const {
    return std::max<qreal>(0.0, static_cast<qreal>(QColor(hex).valueF()));
}

bool ThemeManager::hasCustomAccent() const {
    return (m_themeMode == ZaloLight || m_themeMode == ZaloDark)
           && m_accentPreset != QLatin1String("blue");
}

void ThemeManager::setDarkMode(bool dark) {
    if (m_isDarkMode != dark) {
        m_isDarkMode = dark;
        syncApplicationPalette();
        emit darkModeChanged(m_isDarkMode);
        notifyThemeColorsChanged();
    }
}

void ThemeManager::notifyThemeColorsChanged() {
    refreshSystemPreview();
    refreshThemeTokens();
    emit themeColorsChanged();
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
    pal.setColor(QPalette::ToolTipBase, elevatedSurfaceColor());
    pal.setColor(QPalette::ToolTipText, txt);

    const QColor disabledTxt = inactiveSubtleColor();
    pal.setColor(QPalette::Disabled, QPalette::WindowText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Text, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Highlight, activeDisabledColor());

    QGuiApplication::setPalette(pal);
}

bool ThemeManager::isGtkDesktop(const QString& desktopEnv) {
    return WindowFrame::isGtkDesktop(desktopEnv);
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
        pal.setColor(QPalette::Window, QColor("#222226"));
        pal.setColor(QPalette::Base, QColor("#1D1D20"));
        pal.setColor(QPalette::AlternateBase, QColor("#333337"));
        pal.setColor(QPalette::WindowText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Text, QColor("#FFFFFF"));
        pal.setColor(QPalette::PlaceholderText, QColor("#9A9996"));
    } else {
        pal.setColor(QPalette::Window, QColor("#FAFAFB"));
        pal.setColor(QPalette::Base, QColor("#FFFFFF"));
        pal.setColor(QPalette::AlternateBase, QColor("#FFFFFF"));
        pal.setColor(QPalette::WindowText, QColor("#323237"));
        pal.setColor(QPalette::Text, QColor("#323237"));
        pal.setColor(QPalette::PlaceholderText, QColor("#636363"));
    }
    return pal;
}

bool ThemeManager::adwaitaStyleActive() const {
    return m_isGtkEnv && !isKdeSession();
}

bool ThemeManager::gnomeStyleActive() const {
    return adwaitaStyleActive()
           && qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QStringLiteral("GNOME"), Qt::CaseInsensitive);
}

QColor ThemeManager::systemPaletteColor(QPalette::ColorRole role) const {
    if (m_hasExplicitSystemPalette) {
        const QColor win = m_systemPalette.color(QPalette::Window);
        if (win.isValid() && paletteIsDark(m_systemPalette) == m_isDarkMode) {
            return m_systemPalette.color(role);
        }
    }
    if (adwaitaStyleActive()) {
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
    const QColor win = m_systemPalette.color(QPalette::Window);
    if (!win.isValid() || paletteIsDark(m_systemPalette) != m_isDarkMode) return QColor();
    return m_systemPalette.color(role);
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

namespace {
QColor withAlpha(QColor color, qreal alpha) {
    color.setAlphaF(float(alpha));
    return color;
}
}

QColor ThemeManager::glassTintColor() const {
    return withAlpha(surfaceColor(), m_isDarkMode ? 0.68 : 0.6);
}

QColor ThemeManager::surfaceAlpha55Color() const {
    return withAlpha(surfaceColor(), 0.55);
}

QColor ThemeManager::surfaceAlpha90Color() const {
    return withAlpha(surfaceColor(), 0.9);
}

QColor ThemeManager::surfaceAlpha96Color() const {
    return withAlpha(surfaceColor(), 0.96);
}

QColor ThemeManager::textAlpha10Color() const {
    return withAlpha(textColor(), 0.1);
}

QColor ThemeManager::accentLighterColor() const {
    return accentColor().lighter(115);
}

QColor ThemeManager::successLighterColor() const {
    return successColor().lighter(115);
}

}
