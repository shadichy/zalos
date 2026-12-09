#pragma once

#include <functional>

#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

#include <QObject>
#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QVariant>
#ifndef ZALOS_PLATFORM_ANDROID
#include <QDBusVariant>
#endif
#include <QFileSystemWatcher>
#include <QTimer>

namespace Zalos::Core::Platform {

struct ZaloPalette;

class ThemeManager : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool isDarkMode READ isDarkMode WRITE setDarkMode NOTIFY darkModeChanged FINAL)
    Q_PROPERTY(int themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged FINAL)
    Q_PROPERTY(int lightVariant READ lightVariant WRITE setLightVariant NOTIFY themeVariantChanged FINAL)
    Q_PROPERTY(int darkVariant READ darkVariant WRITE setDarkVariant NOTIFY themeVariantChanged FINAL)
    Q_PROPERTY(QString systemFontFamily READ systemFontFamily WRITE setSystemFontFamily NOTIFY systemFontFamilyChanged FINAL)
    Q_PROPERTY(QString fontChoice READ fontChoice WRITE setFontChoice NOTIFY fontChoiceChanged FINAL)
    Q_PROPERTY(QString defaultFontFamily READ defaultFontFamily CONSTANT FINAL)
    Q_PROPERTY(QString desktopFontFamily READ desktopFontFamily NOTIFY desktopFontFamilyChanged FINAL)
    Q_PROPERTY(QColor systemAccentColor READ systemAccentColor NOTIFY systemAccentColorChanged FINAL)
    Q_PROPERTY(bool isWayland READ isWayland CONSTANT FINAL)
    Q_PROPERTY(bool isGtkEnvironment READ isGtkEnvironment CONSTANT FINAL)
    Q_PROPERTY(QColor primaryColor READ primaryColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railBackgroundColor READ railBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(bool railIsLight READ railIsLight NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railForegroundColor READ railForegroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSurfaceTint READ railSurfaceTint NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSurfaceActiveTint READ railSurfaceActiveTint NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBackgroundColor READ chatBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor surfaceColor READ surfaceColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor cardBackgroundColor READ cardBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryTextColor READ secondaryTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor borderColor READ borderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBubbleMine READ chatBubbleMine NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBubbleTheir READ chatBubbleTheir NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor hoverColor READ hoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor hoverClearColor READ hoverClearColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlFillColor READ controlFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlFillHoverColor READ controlFillHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlBorderColor READ controlBorderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor mediaPlaceholderColor READ mediaPlaceholderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railHoverClearColor READ railHoverClearColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor selectedColor READ selectedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor pinnedColor READ pinnedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inputFillColor READ inputFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inputFillHoverColor READ inputFillHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor dividerColor READ dividerColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor placeholderColor READ placeholderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor iconColor READ iconColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentColor READ accentColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentHoverColor READ accentHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentTonalColor READ accentTonalColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentTonalTextColor READ accentTonalTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor buttonFillColor READ buttonFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor buttonHoverColor READ buttonHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor buttonTextColor READ buttonTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor selectionTextColor READ selectionTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(bool systemButtonStyle READ hasSystemButtonColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor disabledButtonFillColor READ disabledButtonFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor disabledButtonTextColor READ disabledButtonTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryButtonFillColor READ secondaryButtonFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryButtonHoverColor READ secondaryButtonHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryButtonBorderColor READ secondaryButtonBorderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryButtonTextColor READ secondaryButtonTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor tonalButtonFillColor READ tonalButtonFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor tonalButtonHoverColor READ tonalButtonHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor tonalButtonTextColor READ tonalButtonTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor linkColor READ linkColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor badgeColor READ badgeColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor successColor READ successColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor errorBackgroundColor READ errorBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor warningBackgroundColor READ warningBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor infoBackgroundColor READ infoBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railHoverColor READ railHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSelectedColor READ railSelectedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QVariantMap systemPreview READ systemPreview NOTIFY systemPreviewChanged FINAL)
    Q_PROPERTY(QColor timestampColor READ timestampColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor reactionBackgroundColor READ reactionBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QString emojiFontFamily READ emojiFontFamily CONSTANT FINAL)
    Q_PROPERTY(QColor uiAccentColor READ uiAccentColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor activenessColor READ activenessColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor uiLinkColor READ uiLinkColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor reactionSurfaceColor READ reactionSurfaceColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inactiveSubtleColor READ inactiveSubtleColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inactiveDisabledColor READ inactiveDisabledColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor activeDisabledColor READ activeDisabledColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor dropOverlayColor READ dropOverlayColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(qreal uiScale READ uiScale NOTIFY uiScaleChanged FINAL)
    Q_PROPERTY(int effectiveInterfaceScale READ effectiveInterfaceScale NOTIFY uiScaleChanged FINAL)
    Q_PROPERTY(QStringList titleBarLeftButtons READ titleBarLeftButtons NOTIFY windowButtonLayoutChanged FINAL)
    Q_PROPERTY(QStringList titleBarRightButtons READ titleBarRightButtons NOTIFY windowButtonLayoutChanged FINAL)

public:
    struct GtkCssColors {
        QColor windowBg;
        QColor windowFg;
        QColor viewBg;
        QColor cardBg;
        QColor headerbarBg;
        QColor accentBg;
        bool hasAny() const {
            return windowBg.isValid() || windowFg.isValid() || viewBg.isValid()
                   || cardBg.isValid() || headerbarBg.isValid() || accentBg.isValid();
        }
    };
    struct WindowButtonLayout {
        QStringList left;
        QStringList right;
    };

    static inline ThemeManager* s_instance = nullptr;
    enum ThemeMode {
        ZaloLight = 0,
        ZaloDark = 1,
        SystemTheme = 2
    };
    Q_ENUM(ThemeMode)
    enum LightVariant {
        LightStandard = 0,
        LightSoft = 1,
        LightHighContrast = 2
    };
    Q_ENUM(LightVariant)
    enum DarkVariant {
        DarkStandard = 0,
        DarkBlack = 1,
        DarkHighContrast = 2
    };
    Q_ENUM(DarkVariant)

    explicit ThemeManager(QObject* parent = nullptr);

    bool isDarkMode() const { return m_isDarkMode; }
    Q_INVOKABLE void setDarkMode(bool dark);

    int themeMode() const { return m_themeMode; }
    Q_INVOKABLE void setThemeMode(int mode);

    int lightVariant() const { return m_lightVariant; }
    int darkVariant() const { return m_darkVariant; }
    Q_INVOKABLE void setLightVariant(int variant);
    Q_INVOKABLE void setDarkVariant(int variant);
    static int normalizeVariant(int variant);
    Q_INVOKABLE QColor previewColor(int mode, int variant, const QString& role) const;
    QVariantMap systemPreview() const;
    Q_INVOKABLE QColor systemPreviewColor(const QString& role) const;
    Q_INVOKABLE bool systemPreviewDark() const;
    Q_INVOKABLE QString uiLinkColorHex() const;

    QString systemFontFamily() const { return m_systemFontFamily; }
    Q_INVOKABLE void setSystemFontFamily(const QString& family);
    static QString desktopFontChoice() { return QStringLiteral(":desktop"); }
    QString fontChoice() const { return m_fontChoice; }
    void setFontChoice(const QString& choice);
    QString defaultFontFamily() const { return fallbackUiFamily(); }
    QString emojiFontFamily() const { return registerEmojiFallbackFont(); }
    QString desktopFontFamily() const { return m_desktopFontFamily; }
    Q_INVOKABLE QStringList availableFontFamilies();
    static QString baseFontFamily(const QString& family, const QStringList& installed);
    static QString familyFromFontSpec(const QString& spec);
    static QString registerEmojiFallbackFont();
    static QString fallbackUiFamily();
    static QString installedFamilyName(const QString& family);
    static bool isEmojiOrSymbolFamily(const QString& family);
    static bool isUsableUiFamily(const QString& family);
    static QString chooseUiFont(const QStringList& specs, const std::function<bool(const QString&)>& usable,
                                const QString& fallback);
    static void applyEmojiFallbackToFamily(const QString& family);
    static constexpr int kMinInterfaceScale = 80;
    static constexpr int kMaxInterfaceScale = 150;
    static constexpr int kInterfaceScaleStep = 5;
    static int normalizeScalePercent(int pct);

    qreal uiScale() const { return m_uiScale; }
    int effectiveInterfaceScale() const { return m_effectiveScale; }
    Q_INVOKABLE void setInterfaceScalePercent(int pct);
    QStringList titleBarLeftButtons() const { return m_titleBarLeftButtons; }
    QStringList titleBarRightButtons() const { return m_titleBarRightButtons; }

    static double contrastRatio(const QColor& fg, const QColor& bg);
    static double oklabLightness(const QColor& color);
    static QColor liftLightness(const QColor& color, double deltaL);
    static QColor ensureContrast(const QColor& fg, const QColor& bg, double minRatio, bool preferLighter);

    QColor systemAccentColor() const { return m_systemAccentColor; }

    bool isWayland() const;
    bool isGtkEnvironment() const;

    QColor primaryColor() const;
    QColor railBackgroundColor() const;
    bool railIsLight() const;
    QColor railForegroundColor() const;
    QColor railSurfaceTint() const;
    QColor railSurfaceActiveTint() const;
    QColor chatBackgroundColor() const;
    QColor backgroundColor() const;
    QColor surfaceColor() const;
    QColor cardBackgroundColor() const;
    QColor textColor() const;
    QColor secondaryTextColor() const;
    QColor borderColor() const;
    QColor chatBubbleMine() const;
    QColor chatBubbleTheir() const;
    QColor hoverColor() const;
    QColor hoverClearColor() const { QColor c = hoverColor(); c.setAlpha(0); return c; }
    QColor railHoverClearColor() const { QColor c = railHoverColor(); c.setAlpha(0); return c; }
    QColor selectedColor() const;
    QColor pinnedColor() const;
    QColor inputFillColor() const;
    QColor inputFillHoverColor() const;
    QColor controlFillColor() const;
    QColor controlFillHoverColor() const;
    QColor controlBorderColor() const;
    QColor mediaPlaceholderColor() const;
    QColor dividerColor() const;
    QColor placeholderColor() const;
    QColor iconColor() const;
    QColor accentColor() const;
    bool hasSystemButtonColor() const;
    QColor buttonFillColor() const;
    QColor buttonHoverColor() const;
    QColor buttonTextColor() const;
    QColor selectionTextColor() const;
    QColor disabledButtonFillColor() const;
    QColor disabledButtonTextColor() const;
    QColor secondaryButtonFillColor() const;
    QColor secondaryButtonHoverColor() const;
    QColor secondaryButtonBorderColor() const;
    QColor secondaryButtonTextColor() const;
    QColor tonalButtonFillColor() const;
    QColor tonalButtonHoverColor() const;
    QColor tonalButtonTextColor() const;
    QColor accentHoverColor() const;
    QColor accentTonalColor() const;
    QColor accentTonalTextColor() const;
    QColor linkColor() const;
    QColor badgeColor() const;
    QColor successColor() const;
    QColor errorBackgroundColor() const;
    QColor warningBackgroundColor() const;
    QColor infoBackgroundColor() const;
    QColor railHoverColor() const;
    QColor railSelectedColor() const;
    QColor timestampColor() const;
    QColor reactionBackgroundColor() const;

    QColor uiAccentColor() const;
    QColor activenessColor() const;
    QColor uiLinkColor() const;
    QColor reactionSurfaceColor() const;
    QColor inactiveSubtleColor() const;
    QColor inactiveDisabledColor() const;
    QColor activeDisabledColor() const;
    QColor dropOverlayColor() const;

    Q_INVOKABLE void toggleTheme();

    static bool isGtkDesktop(const QString& desktopEnv);
    static GtkCssColors gtkColorsFromCss(const QByteArray& content);
    static QPalette adwaitaPalette(bool dark);
    static QPalette buildAdwaitaPalette(bool dark);
    static QString gtkFontFromSettingsIni(const QByteArray& content);
    static QString gtkDecorationLayoutFromSettingsIni(const QByteArray& content);
    static WindowButtonLayout parseWindowButtonLayout(const QString& spec);
    static bool kdeDarkFromGlobals(const QByteArray& content, bool* known);
    static QColor kdeAccentFromGlobals(const QByteArray& content);
    static bool gtkDarkFromSettingsIni(const QByteArray& content, bool* known);
    static bool portalColorSchemeFromVariant(const QVariant& raw, bool* known);
    static QColor portalAccentFromVariant(const QVariant& raw);
    static bool paletteIsDark(const QPalette& pal);
    static QString resolveFontSpecForTesting(const QString& spec);
    void setSystemPaletteForTesting(const QPalette& pal) {
        m_systemPalette = pal;
        m_hasExplicitSystemPalette = true;
        m_gtkCssRoles = {};
        m_systemIsDark = paletteIsDark(pal);
        if (m_themeMode == 2) {
            m_isDarkMode = m_systemIsDark;
            syncApplicationPalette();
            emit themeColorsChanged();
        }
        refreshSystemPreview();
    }
    void setGtkEnvironmentForTesting(bool on) {
        if (m_isGtkEnv == on) return;
        m_isGtkEnv = on;
        if (m_themeMode == 2) {
            syncApplicationPalette();
            emit themeColorsChanged();
        }
        refreshSystemPreview();
    }
    void setGtkCssForTesting(const QByteArray& css);
    void setWindowButtonLayoutForTesting(const QString& spec);

signals:
    void darkModeChanged(bool isDark);
    void themeModeChanged(int mode);
    void themeVariantChanged();
    void themeColorsChanged();
    void systemPreviewChanged();
    void systemFontFamilyChanged(const QString& family);
    void fontChoiceChanged();
    void desktopFontFamilyChanged();
    void systemAccentColorChanged(const QColor& color);
    void uiScaleChanged();
    void windowButtonLayoutChanged();

public slots:
    void detectGnomeOrPortalTheme();
    void detectSystemAccentColor();
    void onPortalSettingChanged(const QString& ns, const QString& key);
#ifndef ZALOS_PLATFORM_ANDROID
    void onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value);
#endif

private:
    void initSystemThemeDetection();
    void detectKdeTheme();
    void detectGtkTheme();
    void applyGtkCssColors(const GtkCssColors& colors);
    void watchKdeGlobals();
    void watchGtkConfigs();
    void detectSystemFont();
    void detectWindowButtonLayout();
    void applyWindowButtonLayout(const QString& spec, bool persist);
    void applyDetectedFont(const QString& family);
    void applyFontChoice();
    bool followsDesktopFont() const { return m_fontChoice == desktopFontChoice(); }
    void applySystemAccentColor(const QColor& detectedAccent);
    void applyPortalDarkMode(bool dark);
    bool fallbackLocalDarkMode();
    void syncApplicationPalette();
    QVariantMap computeSystemPreview() const;
    void refreshSystemPreview();
    void recomputeUiScale();
    QColor systemPaletteColor(QPalette::ColorRole role) const;
    const ZaloPalette* zaloPalette() const;

    struct GtkPaletteRoles {
        QColor window;
        QColor windowText;
        QColor base;
        QColor alternateBase;
        bool dark{false};
        bool valid{false};
    };

    int m_themeMode{2};
    int m_lightVariant{LightStandard};
    int m_darkVariant{DarkStandard};
    bool m_isDarkMode{false};
    bool m_systemIsDark{false};
    mutable QVariantMap m_systemPreview;
    bool m_isGtkEnv{false};
    bool m_hasExplicitSystemPalette{false};
    bool m_accentFromGtkCss{false};
    QColor m_systemAccentColor;
    QColor m_gtkCssAccent;
    QPalette m_systemPalette;
    GtkPaletteRoles m_gtkCssRoles;
    QString m_systemFontFamily;
    QString m_fontChoice;
    QString m_desktopFontFamily;
    QStringList m_availableFontFamilies;
    QStringList m_titleBarLeftButtons;
    QStringList m_titleBarRightButtons{QStringLiteral("minimize"), QStringLiteral("maximize"), QStringLiteral("close")};
    int m_configuredScale{100};
    int m_effectiveScale{100};
    qreal m_uiScale{1.0};
    QFileSystemWatcher* m_kdeWatcher{nullptr};
    QTimer m_kdeDebounce;
    QFileSystemWatcher* m_gtkWatcher{nullptr};
    QTimer m_gtkDebounce;
};

}
