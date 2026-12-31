/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/

#include "windowstasksmodel.h"

#include "libtaskmanager_debug.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <KApplicationTrader>
#include <KService>
#include <KSycoca>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>

// last: these headers define macros such as "interface" and "small"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <appmodel.h>
#include <dwmapi.h>
#include <propsys.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace
{
// HSHELL_* values (not all are in the public SDK headers)
constexpr WPARAM kWindowCreated = 1;
constexpr WPARAM kWindowDestroyed = 2;
constexpr WPARAM kWindowActivated = 4;
constexpr WPARAM kRedraw = 6;
constexpr WPARAM kMonitorChanged = 16; // HSHELL_MONITORCHANGED: the window went to another screen
constexpr WPARAM kRudeAppActivated = 0x8004;
constexpr WPARAM kFlash = 0x8006;

const wchar_t kHookClass[] = L"KFenetreTasksShellHook";

/// Undoes the quoting of one Exec= argument ("..." with backslash escapes and doubled percent signs).
QString unquoteExecArgument(const QString &text)
{
    const QString arg = text.trimmed();
    const bool quoted = arg.startsWith(QLatin1Char('"'));
    QString out;
    for (qsizetype i = quoted ? 1 : 0; i < arg.size(); ++i) {
        const QChar c = arg.at(i);
        if (quoted && c == QLatin1Char('"')) {
            break;
        }
        if (!quoted && c.isSpace()) {
            break;
        }
        const bool escape = (quoted && c == QLatin1Char('\\')) || (c == QLatin1Char('%') && i + 1 < arg.size() && arg.at(i + 1) == QLatin1Char('%'));
        if (escape && i + 1 < arg.size()) {
            ++i;
        }
        out += arg.at(i);
    }
    return out;
}

/// The .desktop entries of the installed applications, so that windows match pinned launchers and show the
/// application's name and icon.
struct ServiceIndex {
    QHash<QString, KService::Ptr> byExe; ///< lower-case base name of the program that Exec runs
    QHash<QString, KService::Ptr> byAppId; ///< lower-case AppUserModelID (kfenetre-appsync entries of Store apps)
    bool built = false;

    void build()
    {
        byExe.clear();
        byAppId.clear();
        const KService::List services = KApplicationTrader::query([](const KService::Ptr &) {
            return true;
        });
        const QString launchOption = QStringLiteral(" --launch ");
        for (const KService::Ptr &svc : services) {
            const QString exec = svc->exec().trimmed();
            QString first;
            if (exec.startsWith(QLatin1Char('"'))) {
                first = exec.mid(1, qMax(qsizetype(0), exec.indexOf(QLatin1Char('"'), 1) - 1));
            } else {
                first = exec.section(QLatin1Char(' '), 0, 0);
            }
            const QString base = QFileInfo(first).completeBaseName().toLower();
            if (base == QLatin1String("kfenetre-appsync")) {
                // "<dir>/kfenetre-appsync.exe" --launch "<AppUserModelID>"
                const qsizetype option = exec.indexOf(launchOption);
                const QString appId = option < 0 ? QString() : unquoteExecArgument(exec.mid(option + launchOption.size())).toLower();
                if (!appId.isEmpty() && !byAppId.contains(appId)) {
                    byAppId.insert(appId, svc);
                }
                continue;
            }
            if (!base.isEmpty() && !byExe.contains(base)) {
                byExe.insert(base, svc);
            }
        }
        built = true;
    }
};

ServiceIndex &serviceIndex()
{
    static ServiceIndex index;
    if (!index.built) {
        index.build();
    }
    return index;
}

QIcon windowIcon(HWND hwnd)
{
    HICON hicon = nullptr;
    DWORD_PTR r = 0;
    for (WPARAM kind : {ICON_BIG, ICON_SMALL2, ICON_SMALL}) {
        if (SendMessageTimeoutW(hwnd, WM_GETICON, kind, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &r) && r) {
            hicon = reinterpret_cast<HICON>(r);
            break;
        }
    }
    if (!hicon) {
        hicon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
    }
    if (!hicon) {
        hicon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICONSM));
    }
    if (!hicon) {
        return {};
    }
    ICONINFO info{};
    if (!GetIconInfo(hicon, &info)) {
        return {};
    }
    BITMAP bm{};
    GetObject(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bm), &bm);
    const int w = bm.bmWidth, h = bm.bmHeight;
    QImage img;
    if (info.hbmColor && w > 0 && h > 0) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        img = QImage(w, h, QImage::Format_ARGB32);
        HDC dc = GetDC(nullptr);
        GetDIBits(dc, info.hbmColor, 0, h, img.bits(), &bi, DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        // Icons without an alpha channel decode with alpha 0; make them opaque.
        bool anyAlpha = false;
        for (int y = 0; y < h && !anyAlpha; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                if (qAlpha(line[x])) {
                    anyAlpha = true;
                    break;
                }
            }
        }
        if (!anyAlpha) {
            img = img.convertToFormat(QImage::Format_RGB32);
        }
    }
    if (info.hbmColor) {
        DeleteObject(info.hbmColor);
    }
    if (info.hbmMask) {
        DeleteObject(info.hbmMask);
    }
    return img.isNull() ? QIcon() : QIcon(QPixmap::fromImage(img));
}

QString windowTitle(HWND hwnd)
{
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) {
        return {};
    }
    QString title(len + 1, QChar());
    const int got = GetWindowTextW(hwnd, reinterpret_cast<wchar_t *>(title.data()), len + 1);
    title.truncate(got);
    return title;
}

QString processPath(DWORD pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
        return {};
    }
    wchar_t buffer[MAX_PATH * 4];
    DWORD size = static_cast<DWORD>(std::size(buffer));
    QString path;
    if (QueryFullProcessImageNameW(process, 0, buffer, &size)) {
        path = QString::fromWCharArray(buffer, static_cast<int>(size));
    }
    CloseHandle(process);
    return path;
}

// Store (UWP) apps draw into a frame window that belongs to ApplicationFrameHost.exe: it has no icon of its own and
// its process says nothing about the app. Like the Windows taskbar, identify these by their AppUserModelID.
// The lookups below come from the MKKrisz plasma-windows fork (plasma-workspace 0018, Plasma Windows contributors).
bool isAppFrame(HWND hwnd)
{
    wchar_t name[64] = {};
    GetClassNameW(hwnd, name, static_cast<int>(std::size(name)));
    return !std::wcscmp(name, L"ApplicationFrameWindow");
}

QString appIdOfProcess(DWORD pid)
{
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!process) {
        return {};
    }
    wchar_t buffer[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    UINT32 length = APPLICATION_USER_MODEL_ID_MAX_LENGTH;
    QString id;
    // fails for programs that are not packaged
    if (GetApplicationUserModelId(process, &length, buffer) == ERROR_SUCCESS) {
        id = QString::fromWCharArray(buffer);
    }
    CloseHandle(process);
    return id;
}

QString appIdOfWindow(HWND hwnd, DWORD pid, bool frame)
{
    // 1. the ID set on the window itself, as Store app frames have
    static const PROPERTYKEY appIdKey = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
    QString id;
    IPropertyStore *store = nullptr;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))) && store) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(store->GetValue(appIdKey, &value)) && value.vt == VT_LPWSTR && value.pwszVal) {
            id = QString::fromWCharArray(value.pwszVal);
        }
        PropVariantClear(&value);
        store->Release();
    }
    if (!id.isEmpty()) {
        return id;
    }
    if (frame) {
        // 2. the app's own window inside the frame
        const HWND core = FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
        DWORD corePid = 0;
        if (core) {
            GetWindowThreadProcessId(core, &corePid);
        }
        return corePid != pid ? appIdOfProcess(corePid) : QString();
    }
    // 3. packaged desktop apps (Terminal, Notepad) own their window
    return appIdOfProcess(pid);
}

/// The shell gives out 32-bit premultiplied DIB sections, usually bottom-up. QImage::fromHBITMAP() drops their alpha.
QImage imageFromShellBitmap(HBITMAP bitmap)
{
    DIBSECTION section{};
    if (GetObjectW(bitmap, sizeof(section), &section) != sizeof(section) || !section.dsBm.bmBits || section.dsBm.bmBitsPixel != 32) {
        return {};
    }
    const int w = section.dsBm.bmWidth;
    const int h = section.dsBm.bmHeight;
    const bool bottomUp = section.dsBmih.biHeight > 0;
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h && !image.isNull(); ++y) {
        const auto *line = static_cast<const uchar *>(section.dsBm.bmBits) + qsizetype(bottomUp ? h - 1 - y : y) * section.dsBm.bmWidthBytes;
        std::memcpy(image.scanLine(y), line, size_t(w) * 4);
    }
    return image;
}

/// Name and icon from the Start menu's application list, for Store apps without a .desktop entry (just installed).
void lookUpInAppsFolder(const QString &appId, QString &name, QIcon &icon)
{
    const std::wstring path = QString(QStringLiteral("shell:AppsFolder\\") + appId).toStdWString();
    IShellItem *item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) || !item) {
        return;
    }
    wchar_t *text = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &text)) && text) {
        name = QString::fromWCharArray(text);
        CoTaskMemFree(text);
    }
    IShellItemImageFactory *factory = nullptr;
    if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&factory))) && factory) {
        HBITMAP bitmap = nullptr;
        if (SUCCEEDED(factory->GetImage(SIZE{64, 64}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) && bitmap) {
            const QImage image = imageFromShellBitmap(bitmap);
            if (!image.isNull()) {
                icon = QIcon(QPixmap::fromImage(image));
            }
            DeleteObject(bitmap);
        }
        factory->Release();
    }
    item->Release();
}

/// What application a window belongs to.
struct WindowIdentity {
    QString path; ///< program that owns the window
    QString appId; ///< AppUserModelID, may be empty
    KService::Ptr service; ///< matching .desktop entry, may be null
    QString name;
    QIcon icon; ///< the application's icon; the window's own one is preferred except for frames
    bool frame = false; ///< Store app inside an ApplicationFrameHost.exe window
};

WindowIdentity identify(HWND hwnd)
{
    WindowIdentity id;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    id.path = processPath(pid);
    id.frame = isAppFrame(hwnd);
    id.appId = appIdOfWindow(hwnd, pid, id.frame);

    const ServiceIndex &services = serviceIndex();
    if (!id.appId.isEmpty()) {
        id.service = services.byAppId.value(id.appId.toLower());
    }
    const QString exe = QFileInfo(id.path).completeBaseName().toLower();
    if (!id.service && !id.frame && !exe.isEmpty()) {
        id.service = services.byExe.value(exe);
    }

    if (id.service) {
        id.name = id.service->name();
        const QString icon = id.service->icon();
        if (!icon.isEmpty()) {
            id.icon = QDir::isAbsolutePath(icon) ? QIcon(icon) : QIcon::fromTheme(icon);
        }
    } else if (id.frame && !id.appId.isEmpty()) {
        lookUpInAppsFolder(id.appId, id.name, id.icon);
    }
    if (id.name.isEmpty()) {
        id.name = id.frame ? windowTitle(hwnd) : exe;
    }
    return id;
}

/// One of our own popups that take the keyboard (launcher, tray and other applet popups). They belong to a panel;
/// menus and tooltips do not count. From the MKKrisz plasma-windows fork (plasma-workspace 0029).
bool isFocusPopup(const QWindow *window)
{
    return window && window->transientParent() && window->type() != Qt::Popup && window->type() != Qt::ToolTip;
}

bool isOwnFocusPopup(HWND hwnd)
{
    const QWindowList all = QGuiApplication::allWindows();
    for (const QWindow *window : all) {
        if (window->handle() && reinterpret_cast<HWND>(window->winId()) == hwnd) {
            return isFocusPopup(window);
        }
    }
    return false;
}

/// Brings a window to the front because the user asked for it. A click on the panel gives us the right to do so; a
/// global shortcut does not always (the key went to another process), nor does a click while another app holds the
/// foreground. The two fallbacks come from the MKKrisz plasma-windows fork (plasma-workspace 0026).
void bringToForeground(HWND hwnd)
{
    if (GetForegroundWindow() == hwnd || SetForegroundWindow(hwnd)) {
        return;
    }
    const HWND foreground = GetForegroundWindow();
    // Share the input queue of the foreground window meanwhile, so that we count as the foreground process. Not with
    // a hung window: our own input would wait for it.
    const DWORD ownThread = GetCurrentThreadId();
    const DWORD otherThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    bool ok = false;
    if (otherThread && otherThread != ownThread && !IsHungAppWindow(foreground) && AttachThreadInput(ownThread, otherThread, TRUE)) {
        BringWindowToTop(hwnd);
        ok = SetForegroundWindow(hwnd);
        AttachThreadInput(ownThread, otherThread, FALSE);
    }
    if (!ok) {
        // The process that sent the last input may change the foreground window. 0xE8 is an unassigned key.
        INPUT input[2] = {};
        input[0].type = INPUT_KEYBOARD;
        input[0].ki.wVk = 0xE8;
        input[1] = input[0];
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, input, sizeof(INPUT));
        ok = SetForegroundWindow(hwnd);
    }
    if (!ok) {
        qCWarning(TASKMANAGER_DEBUG) << "Windows refused to activate window" << hwnd << "- the foreground window is" << GetForegroundWindow();
    }
}

bool isCloaked(HWND hwnd)
{
    BOOL cloaked = FALSE;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
}

/// The usual "would the Windows taskbar list this window" filter.
bool isTaskbarWindow(HWND hwnd)
{
    if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || isCloaked(hwnd)) {
        return false;
    }
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_NOACTIVATE) {
        return false;
    }
    const bool appWindow = ex & WS_EX_APPWINDOW;
    if ((ex & WS_EX_TOOLWINDOW) && !appWindow) {
        return false;
    }
    if (GetWindow(hwnd, GW_OWNER) && !appWindow) {
        return false;
    }
    // Parts of Windows such as Start and Search. The windows of Store apps are inside an ApplicationFrameWindow.
    wchar_t name[64] = {};
    GetClassNameW(hwnd, name, static_cast<int>(std::size(name)));
    if (!std::wcscmp(name, L"Windows.UI.Core.CoreWindow")) {
        return false;
    }
    return GetWindowTextLengthW(hwnd) > 0;
}
} // namespace

namespace TaskManager
{
class WindowsTasksModel::Private
{
public:
    explicit Private(WindowsTasksModel *q)
        : q(q)
    {
    }

    HWND hwndAt(const QModelIndex &index) const
    {
        if (!index.isValid() || index.row() >= windows.size()) {
            return nullptr;
        }
        return windows.at(index.row());
    }

    int rowOf(HWND hwnd) const
    {
        const auto it = std::find(windows.cbegin(), windows.cend(), hwnd);
        return it == windows.cend() ? -1 : int(it - windows.cbegin());
    }

    void add(HWND hwnd)
    {
        if (rowOf(hwnd) >= 0 || !isTaskbarWindow(hwnd)) {
            return;
        }
        q->beginInsertRows(QModelIndex(), windows.size(), windows.size());
        windows.append(hwnd);
        q->endInsertRows();
        // Apps may set their ID and icon just after showing the window: look again once.
        QTimer::singleShot(1500, q, [this, hwnd]() {
            refreshIdentity(hwnd);
        });
    }

    const WindowIdentity &identity(HWND hwnd)
    {
        auto it = identities.find(hwnd);
        if (it == identities.end()) {
            it = identities.insert(hwnd, identify(hwnd));
        }
        return *it;
    }

    void refreshIdentity(HWND hwnd)
    {
        identities.remove(hwnd);
        changed(hwnd,
                {Qt::DecorationRole,
                 AbstractTasksModel::AppId,
                 AbstractTasksModel::AppName,
                 AbstractTasksModel::GenericName,
                 AbstractTasksModel::LauncherUrl,
                 AbstractTasksModel::LauncherUrlWithoutIcon,
                 AbstractTasksModel::CanLaunchNewInstance});
    }

    void remove(HWND hwnd)
    {
        const int row = rowOf(hwnd);
        if (row < 0) {
            return;
        }
        q->beginRemoveRows(QModelIndex(), row, row);
        windows.removeAt(row);
        q->endRemoveRows();
        flashing.removeAll(hwnd);
        identities.remove(hwnd);
        lastActivated.remove(hwnd);
        if (active == hwnd) {
            active = nullptr;
        }
    }

    void changed(HWND hwnd, const QList<int> &roles = {})
    {
        const int row = rowOf(hwnd);
        if (row >= 0) {
            Q_EMIT q->dataChanged(q->index(row), q->index(row), roles);
        }
    }

    void setActive(HWND hwnd)
    {
        const HWND old = active;
        active = hwnd;
        lastActivated[hwnd] = QDateTime::currentDateTime();
        if (old && old != hwnd) {
            changed(old, {AbstractTasksModel::IsActive});
        }
        // The screen too: a window that was moved to another screen is the active one at that moment.
        QList<int> roles{AbstractTasksModel::IsActive, AbstractTasksModel::LastActivated, AbstractTasksModel::ScreenGeometry};
        if (flashing.removeAll(hwnd)) {
            roles.append(AbstractTasksModel::IsDemandingAttention);
        }
        changed(hwnd, roles);
    }

    /// No task is active: one of our popups has the keyboard, or the active window was minimized. Otherwise a click
    /// on the button of the window used before would minimize it instead of bringing it back.
    void clearActive()
    {
        if (const HWND old = std::exchange(active, nullptr)) {
            changed(old, {AbstractTasksModel::IsActive});
        }
    }

    void handleShellHook(WPARAM what, LPARAM lparam)
    {
        const HWND hwnd = reinterpret_cast<HWND>(lparam);
        switch (what) {
        case kWindowCreated:
            add(hwnd);
            break;
        case kWindowDestroyed:
            remove(hwnd);
            break;
        case kWindowActivated:
        case kRudeAppActivated:
            // The activated window may only now become eligible (e.g. late title).
            add(hwnd);
            setActive(hwnd);
            break;
        case kRedraw:
            if (rowOf(hwnd) < 0) {
                add(hwnd);
            }
            changed(hwnd, {Qt::DisplayRole, AbstractTasksModel::IsMinimized, AbstractTasksModel::IsMaximized});
            break;
        case kMonitorChanged:
            // "Only show tasks from the current screen" filters on this.
            changed(hwnd, {AbstractTasksModel::Geometry, AbstractTasksModel::ScreenGeometry});
            break;
        case kFlash:
            add(hwnd);
            if (!flashing.contains(hwnd)) {
                flashing.append(hwnd);
            }
            changed(hwnd, {AbstractTasksModel::IsDemandingAttention});
            break;
        default:
            break;
        }
    }

    static LRESULT CALLBACK hookProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        auto *self = reinterpret_cast<Private *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && msg == self->shellHookMessage) {
            self->handleShellHook(wp, lp);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    // Store apps: the frame window is created cloaked and uncloaked once the app has drawn. The shell hook only
    // reports the creation, when isTaskbarWindow() still says no. Out of context: nothing is loaded into other processes.
    static void CALLBACK cloakProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG, DWORD, DWORD)
    {
        if (!self || object != OBJID_WINDOW || !hwnd) {
            return;
        }
        if (event == EVENT_OBJECT_UNCLOAKED) {
            self->add(hwnd);
        } else if (event == EVENT_OBJECT_CLOAKED) {
            self->remove(hwnd);
        }
    }

    void start()
    {
        self = this;
        WNDCLASSW wc{};
        wc.lpfnWndProc = &Private::hookProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kHookClass;
        RegisterClassW(&wc); // fails harmlessly if already registered

        // Shell hooks need a real top-level window (not message-only); it is never shown.
        hookWindow = CreateWindowExW(WS_EX_TOOLWINDOW, kHookClass, L"KFenetre shell hook", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        if (hookWindow) {
            SetWindowLongPtrW(hookWindow, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            shellHookMessage = RegisterWindowMessageW(L"SHELLHOOK");
            RegisterShellHookWindow(hookWindow);
        }

        EnumWindows(
            [](HWND hwnd, LPARAM param) -> BOOL {
                auto *self = reinterpret_cast<Private *>(param);
                if (isTaskbarWindow(hwnd)) {
                    self->windows.append(hwnd);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(this));
        cloakHook = SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, &Private::cloakProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

        // New or changed .desktop entries (kfenetre-appsync finds newly installed apps while we run).
        QObject::connect(KSycoca::self(), &KSycoca::databaseChanged, q, [this]() {
            serviceIndex().built = false;
            const QList<HWND> all = windows;
            for (HWND hwnd : all) {
                refreshIdentity(hwnd);
            }
        });

        // EnumWindows is top-to-bottom z-order; keep it for StackingOrder
        active = GetForegroundWindow();

        // Shell hook activation events can be missed, for example
        // for windows that activate before the hook sees them, so also poll the foreground.
        auto *poll = new QTimer(q);
        poll->setInterval(500);
        QObject::connect(poll, &QTimer::timeout, q, [this]() {
            HWND fg = GetForegroundWindow();
            if (!fg) {
                return;
            }
            if (isOwnFocusPopup(fg)) {
                clearActive();
                return;
            }
            HWND root = GetAncestor(fg, GA_ROOTOWNER);
            if (root) {
                fg = root;
            }
            if (fg != active && rowOf(fg) >= 0) {
                setActive(fg);
            } else if (active && IsIconic(active)) {
                clearActive();
            }
        });
        poll->start();
        // Do not wait for the next poll when the launcher or an applet opens.
        QObject::connect(qGuiApp, &QGuiApplication::focusWindowChanged, q, [this](QWindow *window) {
            if (isFocusPopup(window)) {
                clearActive();
            }
        });
    }

    void stop()
    {
        if (cloakHook) {
            UnhookWinEvent(cloakHook);
            cloakHook = nullptr;
        }
        if (self == this) {
            self = nullptr;
        }
        if (hookWindow) {
            DeregisterShellHookWindow(hookWindow);
            SetWindowLongPtrW(hookWindow, GWLP_USERDATA, 0);
            DestroyWindow(hookWindow);
            hookWindow = nullptr;
        }
    }

    WindowsTasksModel *const q;
    QList<HWND> windows;
    QList<HWND> flashing;
    QHash<HWND, QDateTime> lastActivated;
    QHash<HWND, WindowIdentity> identities;
    HWINEVENTHOOK cloakHook = nullptr;
    static inline Private *self = nullptr; // for cloakProc
    HWND hookWindow = nullptr;
    HWND active = nullptr;
    UINT shellHookMessage = 0;
};

WindowsTasksModel::WindowsTasksModel(QObject *parent)
    : AbstractWindowTasksModel(parent)
    , d(new Private(this))
{
    d->start();
}

WindowsTasksModel::~WindowsTasksModel()
{
    d->stop();
}

int WindowsTasksModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : d->windows.size();
}

QModelIndex WindowsTasksModel::index(int row, int column, const QModelIndex &parent) const
{
    if (parent.isValid() || row < 0 || row >= d->windows.size() || column != 0) {
        return {};
    }
    return createIndex(row, column, quintptr(d->windows.at(row)));
}

QVariant WindowsTasksModel::data(const QModelIndex &index, int role) const
{
    const HWND hwnd = d->hwndAt(index);
    if (!hwnd) {
        return {};
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    switch (role) {
    case Qt::DisplayRole:
        return windowTitle(hwnd);
    case Qt::DecorationRole: {
        const WindowIdentity &id = d->identity(hwnd);
        if (id.frame && !id.icon.isNull()) {
            return id.icon;
        }
        const QIcon icon = windowIcon(hwnd);
        return icon.isNull() ? id.icon : icon;
    }
    case AppId:
    case AppName:
    case GenericName:
    case LauncherUrl:
    case LauncherUrlWithoutIcon: {
        const WindowIdentity &id = d->identity(hwnd);
        const KService::Ptr svc = id.service;
        if (role == AppId) {
            if (svc) {
                return svc->desktopEntryName();
            }
            return id.frame && !id.appId.isEmpty() ? id.appId : QFileInfo(id.path).completeBaseName().toLower();
        }
        if (role == AppName) {
            return id.name;
        }
        if (role == GenericName) {
            return svc ? svc->genericName() : QString();
        }
        if (svc) {
            // Our AppDirs are not XDG data dirs, so storage ids are absolute paths: use a file URL.
            if (QDir::isAbsolutePath(svc->storageId())) {
                return QUrl::fromLocalFile(svc->entryPath());
            }
            return QUrl(QStringLiteral("applications:") + svc->storageId());
        }
        // Starting ApplicationFrameHost.exe would open nothing.
        return id.path.isEmpty() || id.frame ? QUrl() : QUrl::fromLocalFile(id.path);
    }
    case WinIdList:
        return QVariantList{qulonglong(reinterpret_cast<quintptr>(hwnd))};
    case MimeType:
        return QStringLiteral("windows/winid");
    case MimeData:
        return QByteArray::number(qulonglong(reinterpret_cast<quintptr>(hwnd)));
    case IsWindow:
        return true;
    case IsStartup:
    case IsLauncher:
    case HasLauncher:
    case IsGroupParent:
    case IsKeepBelow:
    case IsFullScreen:
    case IsFullScreenable:
    case IsVirtualDesktopsChangeable:
    case HasNoBorder:
    case CanSetNoBorder:
    case IsExcludedFromCapture:
    case SkipTaskbar:
    case SkipPager:
    case IsHidden:
        return false;
    case ChildCount:
        return 0;
    case IsGroupable:
    case IsClosable:
    case IsMovable:
    case IsResizable:
    case IsMaximizable:
    case IsMinimizable:
    case IsOnAllVirtualDesktops:
    case IsMapped:
        return true;
    case CanLaunchNewInstance:
        return !d->identity(hwnd).frame || d->identity(hwnd).service;
    case IsActive:
        return hwnd == d->active && !IsIconic(hwnd);
    case IsMaximized:
        return bool(IsZoomed(hwnd));
    case IsMinimized:
        return bool(IsIconic(hwnd));
    case IsKeepAbove:
        return bool(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
    case VirtualDesktops:
        return QVariantList();
    case Geometry: {
        RECT r;
        return GetWindowRect(hwnd, &r) ? QRect(r.left, r.top, r.right - r.left, r.bottom - r.top) : QRect();
    }
    case ScreenGeometry: {
        // The monitor comes from Windows: for a minimized window it is the one the window was on before
        // (its own rectangle is then far outside every screen), and a maximized window belongs to one screen
        // although its frame reaches into the next. Qt keeps the top-left corner of each screen in physical
        // pixels, also when the screens have different scale factors, so that corner finds the QScreen. A
        // window position cannot be given to QGuiApplication::screenAt(): that wants Qt's scaled coordinates.
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            const QPoint corner(mi.rcMonitor.left, mi.rcMonitor.top);
            const auto screens = QGuiApplication::screens();
            for (const QScreen *screen : screens) {
                if (screen->geometry().topLeft() == corner) {
                    return screen->geometry();
                }
            }
        }
        return QRect();
    }
    case Activities:
        return QStringList();
    case IsDemandingAttention:
        return d->flashing.contains(hwnd);
    case AppPid:
        return int(pid);
    case StackingOrder:
        return d->windows.size() - index.row();
    case LastActivated:
        return d->lastActivated.value(hwnd);
    default:
        return {};
    }
}

void WindowsTasksModel::requestActivate(const QModelIndex &index)
{
    if (const HWND hwnd = d->hwndAt(index)) {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        bringToForeground(hwnd);
    }
}

void WindowsTasksModel::requestClose(const QModelIndex &index)
{
    if (const HWND hwnd = d->hwndAt(index)) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

void WindowsTasksModel::requestToggleMinimized(const QModelIndex &index)
{
    if (const HWND hwnd = d->hwndAt(index)) {
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_MINIMIZE);
    }
}

void WindowsTasksModel::requestToggleMaximized(const QModelIndex &index)
{
    if (const HWND hwnd = d->hwndAt(index)) {
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
    }
}

void WindowsTasksModel::requestToggleKeepAbove(const QModelIndex &index)
{
    if (const HWND hwnd = d->hwndAt(index)) {
        const bool top = GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST;
        SetWindowPos(hwnd, top ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        d->changed(hwnd, {IsKeepAbove});
    }
}

}

#include "moc_windowstasksmodel.cpp"
