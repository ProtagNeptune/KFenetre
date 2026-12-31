// SPDX-License-Identifier: GPL-2.0-or-later

#include <KColorScheme>
#include <KColorSchemeManager>
#include <KConfigGroup>
#include <KSharedConfig>

#include <QAccessibilityHints>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QMetaObject>
#include <QObject>
#include <QPalette>
#include <QPixmap>
#include <QPlatformSurfaceEvent>
#include <QQuickStyle>
#include <QSize>
#include <QStandardPaths>
#include <QStringList>
#include <QStyleHints>
#include <QVariant>
#include <QWindow>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qplatformthemeplugin.h>
#include <qpa/qwindowsysteminterface.h>

#include <array>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <windows.h>
#include <dwmapi.h>

using namespace Qt::StringLiterals;

// Light or dark title bars, by the colors of the program. Qt decides this before the new colors are there, and keeps them
// light with dark KDE colors while Windows is light.
static void setTitleBar(QWindow *window)
{
    if (!window->handle() || !window->isTopLevel() || window->flags().testFlag(Qt::FramelessWindowHint)
        || QGuiApplication::styleHints()->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast) {
        return;
    }
    const QPalette palette = QGuiApplication::palette();
    const BOOL dark = palette.color(QPalette::Window).lightness() < palette.color(QPalette::WindowText).lightness();
    DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()), DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
}

// Calls back when KDE's colors change, and when KColorSchemeManager has replaced them after a change of the Windows theme.
class ColorWatcher final : public QObject
{
    Q_OBJECT

public:
    explicit ColorWatcher(std::function<void()> changed)
        : m_changed(std::move(changed))
    {
        // The theme is created inside the constructor of the application: connect once that is done.
        QMetaObject::invokeMethod(this, &ColorWatcher::start, Qt::QueuedConnection);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange) {
            updateTitleBars();
        } else if (event->type() == QEvent::PlatformSurface
                   && static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
            if (auto *window = qobject_cast<QWindow *>(watched)) {
                setTitleBar(window);
            }
        }
        return QObject::eventFilter(watched, event);
    }

private Q_SLOTS:
    void notifyChange(int type, int arg)
    {
        Q_UNUSED(arg)
        if (type == 0) { // PaletteChanged, see kcms/kcms-common_p.h in plasma-workspace
            m_changed();
        }
    }

private:
    void start()
    {
        QDBusConnection::sessionBus().connect(QString(), u"/KGlobalSettings"_s, u"org.kde.KGlobalSettings"_s, u"notifyChange"_s,
                                              this, SLOT(notifyChange(int,int)));
        const auto *hints = QGuiApplication::styleHints();
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this] {
            m_changed();
            updateTitleBars();
        }, Qt::QueuedConnection);
        connect(hints->accessibility(), &QAccessibilityHints::contrastPreferenceChanged, this, [this] { m_changed(); }, Qt::QueuedConnection);
        QCoreApplication::instance()->installEventFilter(this);
        updateTitleBars();
    }

    // Afterwards, so that Qt has done its own part.
    void updateTitleBars()
    {
        if (m_titleBarsPending) {
            return;
        }
        m_titleBarsPending = true;
        QMetaObject::invokeMethod(this, [this] {
            m_titleBarsPending = false;
            const QWindowList windows = QGuiApplication::topLevelWindows();
            for (QWindow *window : windows) {
                setTitleBar(window);
            }
        }, Qt::QueuedConnection);
    }

    const std::function<void()> m_changed;
    bool m_titleBarsPending = false;
};

namespace
{
// Keep private theme selection local to the bin directory beside this plugin tree.
bool isBundledApplication(const QFileInfo &exe)
{
    static const QStringList applications = {
        u"dolphin.exe"_s, u"systemsettings.exe"_s, u"krunner.exe"_s,
        u"kcmshell6.exe"_s, u"kdialog.exe"_s, u"kcolorschemeeditor.exe"_s,
    };
    if (!applications.contains(exe.fileName(), Qt::CaseInsensitive)) {
        return false;
    }

    static int moduleAnchor;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&moduleAnchor), &module)) {
        return false;
    }

    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) {
        return false;
    }
    const QDir pluginDir = QFileInfo(QString::fromWCharArray(path, static_cast<qsizetype>(length))).absoluteDir();
    const QString binDir = QFileInfo(pluginDir.filePath(u"../../../bin"_s)).canonicalFilePath();
    return !binDir.isEmpty() && binDir.compare(exe.canonicalPath(), Qt::CaseInsensitive) == 0;
}

class WindowsPlatformTheme final : public QPlatformTheme
{
public:
    explicit WindowsPlatformTheme(std::unique_ptr<QPlatformTheme> nativeTheme, bool dolphin)
        : m_native(std::move(nativeTheme))
        , m_dolphin(dolphin)
    {
        const auto globals = KSharedConfig::openConfig(u"kdeglobals"_s);
        const KConfigGroup general(globals, "General");
        const KConfigGroup kde(globals, "KDE");
        const KConfigGroup icons(globals, "Icons");
        const KConfigGroup toolbar(globals, "Toolbar style");

        readFont(general, "font", {SystemFont, MessageBoxFont, LabelFont, TipLabelFont, StatusBarFont, PushButtonFont,
                                   CheckBoxFont, RadioButtonFont, ItemViewFont, ListViewFont, HeaderViewFont, ListBoxFont,
                                   ComboMenuItemFont, ComboLineEditFont, GroupBoxTitleFont, TabButtonFont, EditorFont});
        readFont(general, "fixed", {FixedFont});
        readFont(general, "smallestReadableFont", {SmallFont, MiniFont});
        readFont(general, "toolBarFont", {ToolButtonFont});
        readFont(general, "menuFont", {MenuFont, MenuBarFont, MenuItemFont});
        readFont(KConfigGroup(globals, "WM"), "activeFont", {TitleBarFont, MdiSubWindowTitleFont, DockWidgetTitleFont});

        m_style = kde.readEntry("widgetStyle", u"Breeze"_s).trimmed();
        m_iconTheme = icons.readEntry("Theme", u"breeze"_s).trimmed();
        m_menuIcons = kde.readEntry("ShowIconsInMenuItems", true);
        m_buttonIcons = kde.readEntry("ShowIconsOnPushButtons", true);
        m_toolbarIcons = KConfigGroup(globals, "MainToolbarIcons").readEntry("Size", 0);

        const QString label = toolbar.readEntry("ToolButtonStyle", QString()).toLower();
        if (label == u"textbesideicon"_s || label == u"icontextright"_s) {
            m_toolbarStyle = Qt::ToolButtonTextBesideIcon;
        } else if (label == u"textundericon"_s || label == u"icontextbottom"_s) {
            m_toolbarStyle = Qt::ToolButtonTextUnderIcon;
        } else if (label == u"textonly"_s) {
            m_toolbarStyle = Qt::ToolButtonTextOnly;
        } else if (label == u"icononly"_s) {
            m_toolbarStyle = Qt::ToolButtonIconOnly;
        }

        readColors();
        QCoreApplication::instance()->setProperty("kfenetrePlatformTheme", true);
    }

    const QFont *font(Font type) const override
    {
        const auto &font = m_fonts[type];
        return font ? &*font : m_native->font(type);
    }

    const QPalette *palette(Palette type) const override
    {
        if (m_palette && contrastPreference() != Qt::ContrastPreference::HighContrast) {
            // Let Qt widgets inherit the KDE palette, including menus and tooltips.
            return type == SystemPalette || type == ToolTipPalette ? &*m_palette : nullptr;
        }
        return m_native->palette(type);
    }

    QVariant themeHint(ThemeHint hint) const override
    {
        switch (hint) {
        case StyleNames: {
            QStringList styles = m_native->themeHint(hint).toStringList();
            if (contrastPreference() == Qt::ContrastPreference::HighContrast) {
                return styles;
            }
            if (m_dolphin) {
                styles.prepend(u"WindowsVista"_s);
            }
            if (!m_style.isEmpty()) {
                styles.prepend(m_style);
            }
            return styles;
        }
        case SystemIconThemeName:
            if (!m_iconTheme.isEmpty()) {
                return m_iconTheme;
            }
            break;
        case IconThemeSearchPaths: {
            QStringList paths = m_native->themeHint(hint).toStringList();
            for (const auto &location : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
                paths.append(location + u"/icons"_s);
            }
            const QDir bin(QCoreApplication::applicationDirPath());
            paths.append(bin.filePath(u"data/icons"_s));
            paths.append(bin.filePath(u"../share/icons"_s));
            paths.append(u":/icons"_s);
            paths.removeDuplicates();
            return paths;
        }
        case ShowIconsInMenus:
            return m_menuIcons;
        case DialogButtonBoxButtonsHaveIcons:
            return m_buttonIcons;
        case ToolButtonStyle:
            if (m_toolbarStyle) {
                return int(*m_toolbarStyle);
            }
            break;
        case ToolBarIconSize:
            if (m_toolbarIcons > 0) {
                return m_toolbarIcons;
            }
            break;
        default:
            break;
        }
        return m_native->themeHint(hint);
    }

    QPlatformMenuItem *createPlatformMenuItem() const override { return m_native->createPlatformMenuItem(); }
    QPlatformMenu *createPlatformMenu() const override { return m_native->createPlatformMenu(); }
    QPlatformMenuBar *createPlatformMenuBar() const override { return m_native->createPlatformMenuBar(); }
    void showPlatformMenuBar() override { m_native->showPlatformMenuBar(); }
    bool usePlatformNativeDialog(DialogType type) const override { return m_native->usePlatformNativeDialog(type); }
    QPlatformDialogHelper *createPlatformDialogHelper(DialogType type) const override { return m_native->createPlatformDialogHelper(type); }
#if QT_CONFIG(systemtrayicon)
    QPlatformSystemTrayIcon *createPlatformSystemTrayIcon() const override { return m_native->createPlatformSystemTrayIcon(); }
#endif
    Qt::ColorScheme colorScheme() const override { return m_native->colorScheme(); }
    void requestColorScheme(Qt::ColorScheme scheme) override { m_native->requestColorScheme(scheme); }
    Qt::ContrastPreference contrastPreference() const override { return m_native->contrastPreference(); }
    Qt::MotionPreference motionPreference() const override { return m_native->motionPreference(); }
    QPixmap standardPixmap(StandardPixmap pixmap, const QSizeF &size) const override { return m_native->standardPixmap(pixmap, size); }
    QIcon fileIcon(const QFileInfo &file, IconOptions options) const override { return m_native->fileIcon(file, options); }
    QIconEngine *createIconEngine(const QString &name) const override { return m_native->createIconEngine(name); }
#if QT_CONFIG(shortcut)
    QList<QKeySequence> keyBindings(QKeySequence::StandardKey key) const override { return m_native->keyBindings(key); }
    QKeySequence standardButtonShortcut(int button) const override { return m_native->standardButtonShortcut(button); }
#endif
    QString standardButtonText(int button) const override { return m_native->standardButtonText(button); }

private:
    void readColors()
    {
        const auto globals = KSharedConfig::openConfig(u"kdeglobals"_s);
        QString colorPath;
        m_palette.reset();
        if (globals->hasGroup("Colors:View")) {
            colorPath = u"kdeglobals"_s;
            m_palette = KColorScheme::createApplicationPalette(globals);
        } else {
            const QString scheme = KConfigGroup(globals, "General").readEntry("ColorScheme", QString());
            if (!scheme.isEmpty() && scheme == QFileInfo(scheme).fileName()) {
                const QString relativePath = u"color-schemes/"_s + scheme + u".colors"_s;
                const QString bundledPath = QCoreApplication::applicationDirPath() + u"/data/"_s + relativePath;
                colorPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation, relativePath);
                if (colorPath.isEmpty() && QFileInfo(bundledPath).isFile()) {
                    colorPath = bundledPath;
                }
                if (!colorPath.isEmpty()) {
                    m_palette = KColorScheme::createApplicationPalette(KSharedConfig::openConfig(colorPath, KConfig::SimpleConfig));
                }
            }
        }
        // Keep KColorSchemeManager from replacing the selected colours with its Windows default.
        if (!colorPath.isEmpty()) {
            QCoreApplication::instance()->setProperty("KDE_COLOR_SCHEME_PATH", colorPath);
        }
    }

    // KDE's colors changed while the program runs.
    void updateColors()
    {
        if (!KColorSchemeManager::instance()->activeSchemeId().isEmpty()) {
            return; // this program has a color scheme of its own (Dolphin: Configure > Window Color Scheme)
        }
        KSharedConfig::openConfig(u"kdeglobals"_s)->reparseConfiguration();
        KSharedConfig::openConfig()->reparseConfiguration(); // includes kdeglobals
        KSharedConfig::openConfig(u"kdeglobals"_s, KConfig::NoGlobals)->reparseConfiguration(); // Breeze: toolbar colors
        readColors();
        if (!m_palette) {
            return; // nothing chosen in KDE: KColorSchemeManager follows Windows
        }
        // An empty palette stands for the one of this theme; KColorSchemeManager may have set another one.
        QGuiApplication::setPalette(QPalette());
        QWindowSystemInterface::handleThemeChange(); // tooltips
    }

    void readFont(const KConfigGroup &group, const char *key, std::initializer_list<Font> roles)
    {
        const QString serialized = group.readEntry(key, QString());
        if (serialized.isEmpty()) {
            return;
        }

        QFont font(u"Segoe UI"_s);
        if (font.fromString(serialized)) {
            for (Font role : roles) {
                m_fonts[role] = font;
            }
        }
    }

    // qwindows.dll uses its native theme instance when creating windows and file icons.
    const std::unique_ptr<QPlatformTheme> m_native;
    const bool m_dolphin;
    std::array<std::optional<QFont>, NFonts> m_fonts;
    std::optional<QPalette> m_palette;
    QString m_style;
    QString m_iconTheme;
    std::optional<Qt::ToolButtonStyle> m_toolbarStyle;
    int m_toolbarIcons = 0;
    bool m_menuIcons = true;
    bool m_buttonIcons = true;
    // Last: it calls updateColors()
    ColorWatcher m_colorWatcher{[this] { updateColors(); }};
};
}

class KFenetrePlatformThemePlugin final : public QPlatformThemePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformThemeFactoryInterface_iid FILE "kfenetre.json")

public:
    QPlatformTheme *create(const QString &key, const QStringList &) override
    {
        if (key != u"windows"_s || QGuiApplication::platformName() != u"windows"_s || std::strcmp(qVersion(), QT_VERSION_STR) != 0) {
            return nullptr;
        }

        const QFileInfo exe(QCoreApplication::applicationFilePath());
        if (!isBundledApplication(exe)) {
            return nullptr;
        }

        const auto *integration = QGuiApplicationPrivate::platformIntegration();
        std::unique_ptr<QPlatformTheme> native(integration->createPlatformTheme(u"windows"_s));
        if (!native) {
            return nullptr;
        }

        // The pages of System Settings and the "Get New" windows are QML. Without this they have the controls of
        // Windows, which stay light with dark KDE colors. plasma-integration does the same on Linux.
        if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_STYLE")) {
            QQuickStyle::setStyle(u"org.kde.desktop"_s);
        }
        return new WindowsPlatformTheme(std::move(native), exe.fileName().compare(u"dolphin.exe"_s, Qt::CaseInsensitive) == 0);
    }
};

#include "windowsplatformtheme.moc"
