/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/

// kfenetre-tray
//  * creates a window of class "Shell_TrayWnd" so Win32 apps' Shell_NotifyIcon() calls (delivered as
//    WM_COPYDATA, dwData == 1) reach us instead of Explorer's hidden taskbar;
//  * mirrors every notification icon as a StatusNotifierItem (KStatusNotifierItem) that Plasma's
//    system tray applet displays; clicks are sent back to the owning app's callback window;
//  * answers Shell_NotifyIconGetRect() (WM_COPYDATA, dwData == 3), which apps use to place their flyouts;
//  * hosts a minimal org.kde.StatusNotifierWatcher;
//  * forwards everything else (AppBar messages, dwData == 0) to Explorer's real taskbar window.
//
// The icon position reply, the GUID lookup and the hidden host window follow src/trayhost of the MKKrisz
// plasma-windows fork (Plasma Windows contributors, same licence).

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QMenu>
#include <QPixmap>
#include <QPointer>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>

#include <KConfig>
#include <KConfigGroup>
#include <KStatusNotifierItem>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "../core/sessionmutex_win.h"

namespace
{
// ---------------------------------------------------------------- StatusNotifierWatcher
class Watcher : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ items)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered)
    Q_PROPERTY(int ProtocolVersion READ protocolVersion)
public:
    Watcher()
        : m_watcher(new QDBusServiceWatcher(this))
    {
        m_watcher->setConnection(QDBusConnection::sessionBus());
        m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &Watcher::serviceGone);
    }

    bool start()
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/StatusNotifierWatcher"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties)) {
            return false;
        }
        return bus.registerService(QStringLiteral("org.kde.StatusNotifierWatcher"));
    }

    QStringList items() const
    {
        return m_items;
    }
    bool hostRegistered() const
    {
        return true; // the Plasma system tray is the host; report ready so items register right away
    }
    int protocolVersion() const
    {
        return 0;
    }

public Q_SLOTS:
    void RegisterStatusNotifierItem(const QString &serviceOrPath)
    {
        QString service = serviceOrPath;
        QString path = QStringLiteral("/StatusNotifierItem");
        if (serviceOrPath.startsWith(QLatin1Char('/'))) {
            path = serviceOrPath;
            service = message().service();
        }
        const QString id = service + path;
        if (m_items.contains(id)) {
            return;
        }
        m_items.append(id);
        m_watcher->addWatchedService(service);
        Q_EMIT StatusNotifierItemRegistered(id);
    }
    void RegisterStatusNotifierHost(const QString &service)
    {
        m_watcher->addWatchedService(service);
        Q_EMIT StatusNotifierHostRegistered();
    }

Q_SIGNALS:
    void StatusNotifierItemRegistered(const QString &);
    void StatusNotifierItemUnregistered(const QString &);
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();

private:
    void serviceGone(const QString &service)
    {
        m_watcher->removeWatchedService(service);
        const QStringList copy = m_items;
        for (const QString &id : copy) {
            if (id.startsWith(service + QLatin1Char('/'))) {
                m_items.removeAll(id);
                Q_EMIT StatusNotifierItemUnregistered(id);
            }
        }
    }

    QDBusServiceWatcher *m_watcher;
    QStringList m_items;
};

// ---------------------------------------------------------------- tray data (Shell_NotifyIcon wire format)
// Explorer's WM_COPYDATA payload uses 32-bit handle values even on 64-bit Windows.
constexpr DWORD kTraySignature = 0x34753423;
constexpr ULONG_PTR kCopyDataTray = 1;
constexpr ULONG_PTR kCopyDataIconRect = 3;

#pragma pack(push, 4)
struct Nid32 {
    DWORD cbSize;
    DWORD hWnd;
    UINT uID;
    UINT uFlags;
    UINT uCallbackMessage;
    DWORD hIcon;
    WCHAR szTip[128];
    DWORD dwState;
    DWORD dwStateMask;
    WCHAR szInfo[256];
    UINT uVersion; // union with uTimeout
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    DWORD hBalloonIcon;
};
struct TrayData {
    DWORD signature;
    DWORD message;
    Nid32 nid;
};
// Payload of a Shell_NotifyIconGetRect() call.
struct IconIdentifier {
    DWORD signature;
    DWORD message; // 1: wants left/top, 2: wants right/bottom
    DWORD cbSize;
    DWORD padding;
    DWORD hWnd;
    DWORD uID;
    GUID guidItem;
};
#pragma pack(pop)
static_assert(sizeof(IconIdentifier) == 40);

HWND hwndFrom32(DWORD v)
{
    return reinterpret_cast<HWND>(static_cast<LONG_PTR>(static_cast<INT32>(v)));
}

bool isNullGuid(const GUID &guid)
{
    static const GUID null{};
    return IsEqualGUID(guid, null);
}

/// Volume, network and power icons of Windows itself. Plasma has its own widgets for them.
bool isWindowsStatusIcon(const GUID &guid)
{
    static const GUID volume{0x7820ae73, 0x23e3, 0x4229, {0x82, 0xc1, 0xe4, 0x1c, 0xb6, 0x7d, 0x5b, 0x9c}};
    GUID other = guid;
    other.Data1 = volume.Data1;
    return IsEqualGUID(other, volume) && guid.Data1 >= 0x7820ae73 && guid.Data1 <= 0x7820ae75;
}

/// Tells whether Plasma's panel is dark: from the colors of the Plasma style, else from the color scheme.
class PanelColor
{
public:
    bool isDark() const
    {
        return m_dark;
    }

    /// Reads the settings again if they were changed. True if the answer is another one than before.
    bool refresh()
    {
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const QString style = folder + QStringLiteral("/plasmarc");
        const QString colors = folder + QStringLiteral("/kdeglobals");
        const QDateTime styleTime = QFileInfo(style).lastModified();
        const QDateTime colorsTime = QFileInfo(colors).lastModified();
        if (m_known && styleTime == m_styleTime && colorsTime == m_colorsTime) {
            return false;
        }
        m_known = true;
        m_styleTime = styleTime;
        m_colorsTime = colorsTime;

        const QString name = KConfig(style, KConfig::SimpleConfig).group(QStringLiteral("Theme")).readEntry("name", QString());
        QString source;
        if (!name.isEmpty() && name != QLatin1String("default")) {
            source = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("plasma/desktoptheme/%1/colors").arg(name));
        }
        const KConfig scheme(source.isEmpty() ? colors : source, KConfig::SimpleConfig);
        const QStringList rgb = scheme.group(QStringLiteral("Colors:Window")).readEntry("BackgroundNormal", QStringList());
        const bool dark = rgb.size() >= 3 && qGray(rgb.at(0).toInt(), rgb.at(1).toInt(), rgb.at(2).toInt()) < 128;
        const bool changed = dark != m_dark;
        m_dark = dark;
        return changed;
    }

private:
    bool m_known = false;
    bool m_dark = false;
    QDateTime m_styleTime;
    QDateTime m_colorsTime;
};

PanelColor &panelColor()
{
    static PanelColor color;
    return color;
}

/// Many tray icons are plain white or plain black drawings, made for a dark or a light taskbar. Draws them in the
/// color that can be seen on the panel. Icons with colors stay as they are.
QImage readableOnPanel(const QImage &icon, bool darkPanel)
{
    QImage image = icon.convertToFormat(QImage::Format_ARGB32);
    int lightest = -1;
    int darkest = 256;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 96) {
                continue; // the edges are not exact
            }
            const int high = qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel)));
            const int low = qMin(qRed(pixel), qMin(qGreen(pixel), qBlue(pixel)));
            if (high - low > 24) {
                return icon;
            }
            lightest = qMax(lightest, high);
            darkest = qMin(darkest, low);
        }
    }
    const bool white = lightest >= 0 && darkest >= 200;
    const bool black = lightest >= 0 && lightest <= 70;
    if ((!white || darkPanel) && (!black || !darkPanel)) {
        return icon;
    }
    const QRgb color = darkPanel ? qRgb(252, 252, 252) : qRgb(35, 38, 41); // the text colors of Breeze
    for (int y = 0; y < image.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            line[x] = (color & 0x00ffffff) | (QRgb(qAlpha(line[x])) << 24);
        }
    }
    return image;
}

/// Strip of the primary monitor that the panel reserves (what is left outside the work area), in physical pixels.
RECT panelStrip()
{
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi)) {
        return RECT{};
    }
    const RECT m = mi.rcMonitor;
    const RECT w = mi.rcWork;
    if (w.bottom < m.bottom) {
        return RECT{m.left, w.bottom, m.right, m.bottom};
    }
    if (w.top > m.top) {
        return RECT{m.left, m.top, m.right, w.top};
    }
    if (w.right < m.right) {
        return RECT{w.right, m.top, m.right, m.bottom};
    }
    if (w.left > m.left) {
        return RECT{m.left, m.top, w.left, m.bottom};
    }
    // Nothing reserved (auto-hide panel): assume the bottom edge.
    const LONG height = MulDiv(48, int(GetDpiForSystem()), 96);
    return RECT{m.left, m.bottom - height, m.right, m.bottom};
}

/// The end of the panel where the tray normally is, for icons whose real position is not known yet.
RECT defaultIconRect()
{
    const RECT strip = panelStrip();
    const LONG size = qMin(qMin(strip.right - strip.left, strip.bottom - strip.top), LONG(MulDiv(48, int(GetDpiForSystem()), 96)));
    return RECT{strip.right - size, strip.bottom - size, strip.right, strip.bottom};
}

/// Icon-sized rectangle around the clicked point, kept inside the monitor it is on.
RECT iconRectAround(POINT pt)
{
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) {
        return RECT{};
    }
    // The window under the pointer (the panel) knows the DPI of its monitor.
    const HWND under = WindowFromPoint(pt);
    UINT dpi = under ? GetDpiForWindow(under) : 0;
    if (!dpi) {
        dpi = GetDpiForSystem();
    }
    const LONG half = qMax(8, GetSystemMetricsForDpi(SM_CXSMICON, dpi) / 2);
    RECT rect{pt.x - half, pt.y - half, pt.x + half, pt.y + half};
    const LONG dx = qMax(mi.rcMonitor.left - rect.left, 0L) - qMax(rect.right - mi.rcMonitor.right, 0L);
    const LONG dy = qMax(mi.rcMonitor.top - rect.top, 0L) - qMax(rect.bottom - mi.rcMonitor.bottom, 0L);
    OffsetRect(&rect, dx, dy);
    return rect;
}

QImage imageFromHicon(HICON icon)
{
    ICONINFO ii{};
    if (!icon || !GetIconInfo(icon, &ii)) {
        return {};
    }
    QImage result;
    BITMAP bm{};
    if (ii.hbmColor && GetObject(ii.hbmColor, sizeof(bm), &bm)) {
        const int w = bm.bmWidth;
        const int h = bm.bmHeight;
        QImage img(w, h, QImage::Format_ARGB32);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h; // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        HDC dc = GetDC(nullptr);
        GetDIBits(dc, ii.hbmColor, 0, h, img.bits(), &bi, DIB_RGB_COLORS);
        bool hasAlpha = false;
        for (int y = 0; y < h && !hasAlpha; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                if (qAlpha(line[x]) != 0) {
                    hasAlpha = true;
                    break;
                }
            }
        }
        if (!hasAlpha) {
            // Pre-XP style icon: transparency comes from the AND mask.
            QImage mask(w, h, QImage::Format_ARGB32);
            if (ii.hbmMask) {
                BITMAPINFO mi = bi;
                GetDIBits(dc, ii.hbmMask, 0, h, mask.bits(), &mi, DIB_RGB_COLORS);
            }
            for (int y = 0; y < h; ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
                const QRgb *m = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
                for (int x = 0; x < w; ++x) {
                    const bool transparent = (m[x] & 0x00ffffff) != 0;
                    line[x] = transparent ? 0 : (line[x] | 0xff000000);
                }
            }
        }
        ReleaseDC(nullptr, dc);
        result = img;
    }
    if (ii.hbmColor) {
        DeleteObject(ii.hbmColor);
    }
    if (ii.hbmMask) {
        DeleteObject(ii.hbmMask);
    }
    return result;
}

// ---------------------------------------------------------------- one Win32 tray icon
class TrayItem : public QObject
{
    Q_OBJECT
public:
    TrayItem(HWND owner, UINT uid, const GUID &guid, QObject *parent)
        : QObject(parent)
        , m_owner(owner)
        , m_uid(uid)
        , m_guid(guid)
    {
        QString id = QStringLiteral("kfenetre-%1-%2").arg(quintptr(owner), 0, 16).arg(uid);
        if (!isNullGuid(guid)) {
            id += QStringLiteral("-%1").arg(uint(guid.Data1), 0, 16);
        }
        m_item = new KStatusNotifierItem(id, this);
        m_item->setCategory(KStatusNotifierItem::ApplicationStatus);
        m_item->setStandardActionsEnabled(false);
        // The menu is only a trigger: when Plasma asks for it we forward a right click to the app,
        // which pops up its own native menu at the cursor.
        m_menu = new QMenu();
        m_menu->setAttribute(Qt::WA_DontShowOnScreen); // never visible: it only exists to be asked for
        m_menu->addAction(QStringLiteral(" "));
        connect(m_menu, &QMenu::aboutToShow, this, [this]() {
            sendMouse(true);
            // KStatusNotifierItem toggles: if it still thinks the menu is open the next click only hides it.
            QTimer::singleShot(0, m_menu, &QMenu::hide);
        });
        m_item->setContextMenu(m_menu);
        connect(m_item, &KStatusNotifierItem::activateRequested, this, [this](bool, const QPoint &) {
            sendMouse(false);
        });
        connect(m_item, &KStatusNotifierItem::secondaryActivateRequested, this, [this](const QPoint &) {
            beginClick();
            send(WM_MBUTTONDOWN);
            send(WM_MBUTTONUP);
        });
    }
    ~TrayItem() override
    {
        // KStatusNotifierItem may own/delete the menu itself: destroy it first, then the menu only if still alive.
        delete m_item;
        m_item = nullptr;
        if (m_menu) {
            delete m_menu;
        }
    }

    HWND owner() const
    {
        return m_owner;
    }

    /// Same rule as the Windows taskbar: the GUID is the identity when both sides have one.
    bool matches(HWND owner, UINT uid, const GUID &guid) const
    {
        if (!isNullGuid(guid) && !isNullGuid(m_guid)) {
            return IsEqualGUID(guid, m_guid);
        }
        return owner == m_owner && uid == m_uid;
    }

    /// An icon with a GUID can move to another window (the app was restarted).
    void moveTo(HWND owner, UINT uid)
    {
        m_owner = owner;
        m_uid = uid;
    }

    /// Where the icon is on the screen, in physical pixels: known once it was clicked, else the end of the panel.
    RECT rect() const
    {
        if (!IsRectEmpty(&m_rect) && MonitorFromRect(&m_rect, MONITOR_DEFAULTTONULL)) {
            return m_rect;
        }
        return defaultIconRect();
    }

    void update(const Nid32 &nid, bool add)
    {
        if (nid.uFlags & 0x1) { // NIF_MESSAGE
            m_callback = nid.uCallbackMessage;
        }
        if (nid.uFlags & 0x2) { // NIF_ICON
            const QImage img = imageFromHicon(reinterpret_cast<HICON>(static_cast<LONG_PTR>(static_cast<INT32>(nid.hIcon))));
            if (!img.isNull()) {
                m_image = img;
                showImage();
            }
        }
        if (nid.uFlags & 0x4) { // NIF_TIP
            m_tip = QString::fromWCharArray(nid.szTip);
            m_item->setToolTip(QIcon(), m_tip, QString());
            m_item->setTitle(m_tip);
        }
        if (nid.uFlags & 0x8) { // NIF_STATE
            if (nid.dwStateMask & 0x1) { // NIS_HIDDEN
                m_item->setStatus((nid.dwState & 0x1) ? KStatusNotifierItem::Passive : KStatusNotifierItem::Active);
            }
        } else if (add) {
            m_item->setStatus(KStatusNotifierItem::Active);
        }
    }

    /// Shows the icon again, for a panel of another color.
    void showImage()
    {
        if (!m_image.isNull()) {
            m_item->setIconByPixmap(QIcon(QPixmap::fromImage(readableOnPanel(m_image, panelColor().isDark()))));
        }
    }

    void setVersion(UINT version)
    {
        m_version = version;
    }

private:
    void send(UINT event)
    {
        if (!m_callback || !IsWindow(m_owner)) {
            return;
        }
        WPARAM wp;
        LPARAM lp;
        if (m_version >= 4) {
            wp = MAKEWPARAM(m_anchor.x, m_anchor.y);
            lp = MAKELPARAM(event, m_uid);
            qInfo("kfenetre-tray: v4 callback event=0x%x pos=%ld,%ld", event, m_anchor.x, m_anchor.y);
        } else {
            wp = m_uid;
            lp = event;
        }
        PostMessageW(m_owner, m_callback, wp, lp);
    }

    /// Takes the pointer position once, so that all messages of a click and Shell_NotifyIconGetRect() agree.
    void beginClick()
    {
        // The Activate(x, y) coordinates are of no use: Plasma sends 0,0 outside Wayland.
        if (GetCursorPos(&m_anchor)) {
            m_rect = iconRectAround(m_anchor);
        }
        // The app may come to the foreground: its flyout needs that to close again, its TrackPopupMenu() menu to work
        // at all. plasmashell got the click and gives us this right (statusnotifieritemsource.cpp), we pass it on.
        // The app activates the window it wants: activating m_owner here would bring a hidden window to the front.
        DWORD pid = 0;
        if (GetWindowThreadProcessId(m_owner, &pid) && !AllowSetForegroundWindow(pid)) {
            qInfo("kfenetre-tray: no foreground right to pass on (error %lu)", (unsigned long)GetLastError());
        }
    }

    void sendMouse(bool right)
    {
        beginClick();
        if (right) {
            send(WM_RBUTTONDOWN);
            send(WM_RBUTTONUP);
            if (m_version >= 4) {
                send(WM_CONTEXTMENU);
            }
        } else {
            send(WM_LBUTTONDOWN);
            send(WM_LBUTTONUP);
            if (m_version >= 4) {
                send(0x0400 /* NIN_SELECT */);
            }
        }
    }

    HWND m_owner;
    UINT m_uid;
    GUID m_guid;
    POINT m_anchor{};
    RECT m_rect{};
    UINT m_callback = 0;
    UINT m_version = 0;
    QString m_tip;
    QImage m_image;
    KStatusNotifierItem *m_item = nullptr;
    QPointer<QMenu> m_menu;
};

// ---------------------------------------------------------------- Shell_TrayWnd host
class TrayHost : public QObject
{
    Q_OBJECT
public:
    static TrayHost *instance;

    bool start()
    {
        instance = this;
        WNDCLASSW wc{};
        wc.lpfnWndProc = &TrayHost::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"Shell_TrayWnd";
        RegisterClassW(&wc);
        WNDCLASSW nc{};
        nc.lpfnWndProc = DefWindowProcW;
        nc.hInstance = wc.hInstance;
        nc.lpszClassName = L"TrayNotifyWnd";
        RegisterClassW(&nc);

        // Topmost: FindWindow("Shell_TrayWnd") walks the z-order top-down and must find us before Explorer's
        // (hidden) taskbar. Never shown, but placed where the panel is: some apps look up this window to learn
        // where the taskbar is and open their flyout next to it.
        m_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Shell_TrayWnd", L"KFenetreTray", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        if (!m_hwnd) {
            return false;
        }
        m_notifyHwnd = CreateWindowExW(0, L"TrayNotifyWnd", nullptr, WS_CHILD, 0, 0, 0, 0, m_hwnd, nullptr, wc.hInstance, nullptr);
        followPanel();
        panelColor().refresh();
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        // Keep above Explorer's taskbar in the z-order. Only when it is needed: raising our window makes the panel
        // raise itself too (kfenetreKeepOnTop), over any flyout that is open.
        auto *zorder = new QTimer(this);
        zorder->setInterval(250);
        connect(zorder, &QTimer::timeout, this, [this]() {
            if (FindWindowW(L"Shell_TrayWnd", nullptr) != m_hwnd) {
                SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        });
        zorder->start();
        auto *timer = new QTimer(this);
        timer->setInterval(2000);
        connect(timer, &QTimer::timeout, this, [this]() {
            followPanel();
            cleanDead();
            if (panelColor().refresh()) {
                for (TrayItem *item : std::as_const(m_items)) {
                    item->showImage();
                }
            }
        });
        timer->start();
        // Re-announce ourselves so apps re-add icons.
        QTimer::singleShot(500, this, [this]() {
            m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
            PostMessageW(HWND_BROADCAST, m_taskbarCreated, 0, 0);
        });
        return true;
    }

    void stop()
    {
        qDeleteAll(m_items);
        m_items.clear();
        if (m_hwnd) {
            DestroyWindow(m_hwnd);
        }
    }

private:
    TrayItem *find(HWND hwnd, UINT uid, const GUID &guid) const
    {
        for (TrayItem *item : m_items) {
            if (item->matches(hwnd, uid, guid)) {
                return item;
            }
        }
        return nullptr;
    }

    /// Places the (invisible) host window over the panel, with TrayNotifyWnd at its tray end.
    void followPanel()
    {
        const RECT strip = panelStrip();
        if (IsRectEmpty(&strip) || EqualRect(&strip, &m_strip)) {
            return;
        }
        m_strip = strip;
        const int width = strip.right - strip.left;
        const int height = strip.bottom - strip.top;
        SetWindowPos(m_hwnd, nullptr, strip.left, strip.top, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
        if (m_notifyHwnd) {
            const bool horizontal = width >= height;
            const int notifyWidth = horizontal ? width / 5 : width;
            const int notifyHeight = horizontal ? height : height / 5;
            SetWindowPos(m_notifyHwnd, nullptr, width - notifyWidth, height - notifyHeight, notifyWidth, notifyHeight, SWP_NOACTIVATE | SWP_NOZORDER);
        }
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_COPYDATA && instance) {
            return instance->copyData(hwnd, wp, lp);
        }
        if (msg == WM_WINDOWPOSCHANGING && instance && hwnd == instance->m_hwnd) {
            reinterpret_cast<WINDOWPOS *>(lp)->flags &= ~UINT(SWP_SHOWWINDOW); // never visible
            return 0;
        }
        // Everything else that programs and Explorer itself tell "the taskbar", such as a new place for it
        if (((msg >= WM_USER && msg < 0xC000) || msg == WM_COMMAND) && instance && hwnd == instance->m_hwnd) {
            return instance->passOn(msg, wp, lp);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT passOn(UINT msg, WPARAM wp, LPARAM lp) const
    {
        HWND other = nullptr;
        while ((other = FindWindowExW(nullptr, other, L"Shell_TrayWnd", nullptr))) {
            if (other == m_hwnd) {
                continue;
            }
            qDebug("kfenetre-tray: message 0x%x for the Windows taskbar", msg);
            if (!InSendMessage()) {
                PostMessageW(other, msg, wp, lp);
                return 0;
            }
            DWORD_PTR result = 0;
            SendMessageTimeoutW(other, msg, wp, lp, SMTO_ABORTIFHUNG, 1000, &result);
            return LRESULT(result);
        }
        return 0;
    }

    LRESULT forwardToExplorer(WPARAM wp, LPARAM lp)
    {
        HWND other = nullptr;
        while ((other = FindWindowExW(nullptr, other, L"Shell_TrayWnd", nullptr))) {
            if (other == m_hwnd) {
                continue;
            }
            DWORD_PTR result = 0;
            if (SendMessageTimeoutW(other, WM_COPYDATA, wp, lp, SMTO_ABORTIFHUNG, 1000, &result)) {
                return LRESULT(result);
            }
        }
        return FALSE;
    }

    LRESULT copyData(HWND, WPARAM wp, LPARAM lp)
    {
        const auto *cds = reinterpret_cast<const COPYDATASTRUCT *>(lp);
        qInfo("kfenetre-tray: WM_COPYDATA dwData=%llu cbData=%lu", cds ? (unsigned long long)cds->dwData : 0ULL, cds ? (unsigned long)cds->cbData : 0UL);
        if (cds && cds->dwData == kCopyDataIconRect && cds->lpData && cds->cbData >= sizeof(IconIdentifier)) {
            IconIdentifier identifier{};
            memcpy(&identifier, cds->lpData, sizeof(identifier));
            if (const LRESULT position = iconPosition(identifier)) {
                return position;
            }
            return forwardToExplorer(wp, lp); // an icon we do not have
        }
        if (!cds || cds->dwData != kCopyDataTray || !cds->lpData || cds->cbData < sizeof(DWORD) * 2) {
            return forwardToExplorer(wp, lp); // AppBar messages etc.
        }
        TrayData td{};
        memcpy(&td, cds->lpData, qMin<size_t>(cds->cbData, sizeof(td)));
        if (td.signature != kTraySignature) {
            return forwardToExplorer(wp, lp);
        }
        handle(td.message, td.nid);
        return TRUE;
    }

    /// Shell_NotifyIconGetRect(): asked twice, for the top left and for the bottom right corner. Both are packed like
    /// a mouse message, as signed 16-bit values: monitors left of or above the primary one have negative coordinates.
    LRESULT iconPosition(const IconIdentifier &identifier) const
    {
        const HWND hwnd = hwndFrom32(identifier.hWnd);
        const TrayItem *item = find(hwnd, identifier.uID, identifier.guidItem);
        if (!item) {
            qInfo("kfenetre-tray: position of an unknown icon asked, hwnd=%p uid=%u", (void *)hwnd, (unsigned)identifier.uID);
            return 0;
        }
        const RECT rect = item->rect();
        qInfo("kfenetre-tray: icon position %lu asked: %ld,%ld - %ld,%ld", (unsigned long)identifier.message, rect.left, rect.top, rect.right, rect.bottom);
        switch (identifier.message) {
        case 1:
            return MAKELRESULT(rect.left, rect.top);
        case 2:
            return MAKELRESULT(rect.right, rect.bottom);
        default:
            return 0;
        }
    }

    void handle(DWORD message, const Nid32 &nid)
    {
        const HWND hwnd = hwndFrom32(nid.hWnd);
        const GUID guid = (nid.uFlags & 0x20 /* NIF_GUID */) ? nid.guidItem : GUID{};
        qInfo("kfenetre-tray: NIM %lu hwnd=%p uid=%u flags=0x%x", (unsigned long)message, (void *)hwnd, nid.uID, nid.uFlags);
        DWORD ownerPid = 0;
        GetWindowThreadProcessId(hwnd, &ownerPid);
        if (ownerPid == GetCurrentProcessId()) {
            return; // never mirror our own icons (would recurse)
        }
        if (isWindowsStatusIcon(guid)) {
            return;
        }
        TrayItem *item = find(hwnd, nid.uID, guid);
        switch (message) {
        case 0: // NIM_ADD
        case 1: { // NIM_MODIFY
            const bool add = !item;
            if (!item) {
                item = new TrayItem(hwnd, nid.uID, guid, this);
                m_items.append(item);
            } else if (IsWindow(hwnd)) {
                item->moveTo(hwnd, nid.uID);
            }
            item->update(nid, add);
            break;
        }
        case 2: // NIM_DELETE
            if (item) {
                m_items.removeAll(item);
                item->deleteLater(); // never destroy inside the WM_COPYDATA handler
            }
            break;
        case 4: // NIM_SETVERSION
            if (item) {
                item->setVersion(nid.uVersion);
            }
            break;
        default:
            break;
        }
    }

    void cleanDead()
    {
        for (auto it = m_items.begin(); it != m_items.end();) {
            if (!IsWindow((*it)->owner())) {
                (*it)->deleteLater();
                it = m_items.erase(it);
            } else {
                ++it;
            }
        }
    }

    HWND m_hwnd = nullptr;
    HWND m_notifyHwnd = nullptr;
    RECT m_strip{};
    UINT m_taskbarCreated = 0;
    QList<TrayItem *> m_items;
};

TrayHost *TrayHost::instance = nullptr;
} // namespace

int main(int argc, char **argv)
{
    // Match the DPI awareness of the apps we talk to: the cursor position we hand to them in tray
    // callback messages must be in physical pixels, not DPI-virtualised ones.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // Do not export the placeholder menu over DBusMenu: the Plasma tray would render it itself (as a blank
    // popup). Without a Menu object Plasma calls ContextMenu(x, y), which our hidden QMenu turns into a
    // right-click on the owning Win32 app.
    qputenv("KSNI_NO_DBUSMENU", "1");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName(QStringLiteral("kfenetre-tray"));

    // The watcher runs in its own process: KStatusNotifierItem queries it synchronously over D-Bus,
    // which cannot work against a service living in the same event loop.
    const bool watcherMode = app.arguments().contains(QStringLiteral("--watcher"));
    if (!kfenetre::claimSessionInstance(watcherMode ? kfenetre::kTrayWatcherInstance : kfenetre::kTrayHostInstance)) {
        return 1;
    }
    if (watcherMode) {
        Watcher watcher;
        if (!watcher.start()) {
            qWarning("kfenetre-tray: org.kde.StatusNotifierWatcher is already owned");
            return 1;
        }
        return app.exec();
    }
    TrayHost host;
    if (!host.start()) {
        qCritical("kfenetre-tray: cannot create Shell_TrayWnd");
        return 1;
    }
    const int rc = app.exec();
    host.stop();
    return rc;
}

#include "main.moc"
