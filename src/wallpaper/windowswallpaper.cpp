/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "windowswallpaper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QScreen>
#include <QThreadPool>
#include <QUrlQuery>
#include <QWinEventNotifier>

#include <algorithm>
#include <functional>

#include <qt_windows.h>

#include <objbase.h>
#include <shobjidl.h>

using namespace Qt::StringLiterals;

// Calls back when a value of a registry key changes. Windows writes the wallpaper there each time, also for a slideshow,
// while it does not announce every change with a message.
class RegistryWatcher
{
public:
    RegistryWatcher(const wchar_t *path, std::function<void()> callback)
        : m_event(CreateEventW(nullptr, FALSE, FALSE, nullptr))
        , m_callback(std::move(callback))
    {
        if (!m_event || RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_NOTIFY, &m_key) != ERROR_SUCCESS) {
            return;
        }
        m_notifier = std::make_unique<QWinEventNotifier>(m_event);
        QObject::connect(m_notifier.get(), &QWinEventNotifier::activated, m_notifier.get(), [this] {
            watch();
            m_callback();
        });
        watch();
    }

    ~RegistryWatcher()
    {
        m_notifier.reset();
        if (m_key) {
            RegCloseKey(m_key);
        }
        if (m_event) {
            CloseHandle(m_event);
        }
    }

    RegistryWatcher(const RegistryWatcher &) = delete;
    RegistryWatcher &operator=(const RegistryWatcher &) = delete;

private:
    void watch()
    {
        RegNotifyChangeKeyValue(m_key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, m_event, TRUE);
    }

    HANDLE m_event = nullptr;
    HKEY m_key = nullptr;
    std::function<void()> m_callback;
    std::unique_ptr<QWinEventNotifier> m_notifier;
};

namespace
{
QString takeString(LPWSTR string)
{
    const QString result = QString::fromWCharArray(string ? string : L"");
    CoTaskMemFree(string);
    return result;
}

// The name IDesktopWallpaper has for a monitor
QString monitorPath(HMONITOR monitor)
{
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    DISPLAY_DEVICEW device = {};
    device.cb = sizeof(device);
    if (!GetMonitorInfoW(monitor, &info) || !EnumDisplayDevicesW(info.szDevice, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME)) {
        return {};
    }
    return QString::fromWCharArray(device.DeviceID);
}

QRect toRect(const RECT &rect)
{
    return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

BOOL CALLBACK addMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM result)
{
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        *reinterpret_cast<QRect *>(result) |= toRect(info.rcMonitor);
    }
    return TRUE;
}

// Windows scales a spanned image until it covers all screens and centers it. Returns the part on one screen, in image pixels.
QRectF spannedPart(const QSize &image, HMONITOR monitor)
{
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    QRect all;
    EnumDisplayMonitors(nullptr, nullptr, addMonitor, reinterpret_cast<LPARAM>(&all));
    if (image.isEmpty() || all.isEmpty() || !GetMonitorInfoW(monitor, &info)) {
        return {};
    }
    const QRect screen = toRect(info.rcMonitor);
    const qreal scale = std::max(qreal(all.width()) / image.width(), qreal(all.height()) / image.height());
    const qreal left = (image.width() * scale - all.width()) / 2 + screen.left() - all.left();
    const qreal top = (image.height() * scale - all.height()) / 2 + screen.top() - all.top();
    return QRectF(left / scale, top / scale, screen.width() / scale, screen.height() / scale);
}

// Runs in a worker thread: the image can be on a slow drive
WallpaperState readState(HMONITOR monitor)
{
    WallpaperState state;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    QString path;
    DESKTOP_WALLPAPER_POSITION position = DWPOS_FILL;
    IDesktopWallpaper *desktop = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop)))) {
        const std::wstring id = monitorPath(monitor).toStdWString();
        LPWSTR wallpaper = nullptr;
        if (SUCCEEDED(desktop->GetWallpaper(id.empty() ? nullptr : id.c_str(), &wallpaper))) {
            path = takeString(wallpaper);
        }
        desktop->GetPosition(&position);
        COLORREF color = 0;
        if (SUCCEEDED(desktop->GetBackgroundColor(&color))) {
            state.color = QColor(GetRValue(color), GetGValue(color), GetBValue(color));
        }
        desktop->Release();
    } else {
        wchar_t wallpaper[MAX_PATH] = {};
        SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, wallpaper, 0);
        path = QString::fromWCharArray(wallpaper);
    }
    if (SUCCEEDED(initialized)) {
        CoUninitialize();
    }
    if (path.isEmpty()) {
        return state;
    }

    // Windows keeps a JPEG copy, for when the image was deleted or is in a format that Qt cannot read
    const QString copy = qEnvironmentVariable("APPDATA") + u"/Microsoft/Windows/Themes/TranscodedWallpaper"_s;
    const auto canRead = [](const QString &file) {
        QImageReader reader(file);
        reader.setDecideFormatFromContent(true);
        return reader.canRead();
    };
    if (!canRead(path)) {
        path = copy;
        if (!canRead(path)) {
            return state;
        }
    }

    switch (position) {
    case DWPOS_CENTER:
        state.fillMode = 6; // Image.Pad
        state.actualSize = true;
        break;
    case DWPOS_TILE:
        state.fillMode = 3; // Image.Tile
        state.actualSize = true;
        break;
    case DWPOS_STRETCH:
        state.fillMode = 0; // Image.Stretch
        break;
    case DWPOS_FIT:
        state.fillMode = 1; // Image.PreserveAspectFit
        break;
    case DWPOS_SPAN: {
        QImageReader reader(path);
        reader.setDecideFormatFromContent(true);
        // The part is taken before a photo is rotated, but the copy is already upright
        if (reader.transformation() != QImageIOHandler::TransformationNone && canRead(copy)) {
            path = copy;
            reader.setFileName(path);
        }
        state.clip = spannedPart(reader.size(), monitor);
        state.fillMode = state.clip.isEmpty() ? 2 : 0;
        break;
    }
    default:
        break; // DWPOS_FILL: Image.PreserveAspectCrop
    }

    // Programs often reuse a file name, so the time makes the image load again
    state.source = QUrl::fromLocalFile(path);
    QUrlQuery query;
    query.addQueryItem(u"t"_s, QString::number(QFileInfo(path).lastModified().toMSecsSinceEpoch()));
    state.source.setQuery(query);
    return state;
}
}

WindowsWallpaper::WindowsWallpaper(QObject *parent)
    : QObject(parent)
{
    // Several values change at once
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(200);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WindowsWallpaper::refresh);

    const auto refreshSoon = [this] {
        m_refreshTimer.start();
    };
    m_watchers.push_back(std::make_unique<RegistryWatcher>(L"Control Panel\\Desktop", refreshSoon));
    m_watchers.push_back(std::make_unique<RegistryWatcher>(L"Control Panel\\Colors", refreshSoon));

    connect(qGuiApp, &QGuiApplication::screenAdded, &m_refreshTimer, qOverload<>(&QTimer::start));
    connect(qGuiApp, &QGuiApplication::screenRemoved, &m_refreshTimer, qOverload<>(&QTimer::start));
}

WindowsWallpaper::~WindowsWallpaper() = default;

void WindowsWallpaper::setWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    if (m_window) {
        disconnect(m_window, nullptr, &m_refreshTimer, nullptr);
    }
    m_window = window;
    if (window) {
        const auto start = qOverload<>(&QTimer::start);
        connect(window, &QWindow::screenChanged, &m_refreshTimer, start);
        connect(window, &QWindow::xChanged, &m_refreshTimer, start);
        connect(window, &QWindow::yChanged, &m_refreshTimer, start);
        connect(window, &QWindow::widthChanged, &m_refreshTimer, start);
        connect(window, &QWindow::heightChanged, &m_refreshTimer, start);
        refresh();
    }
    Q_EMIT windowChanged();
}

void WindowsWallpaper::refresh()
{
    if (!m_window) {
        return;
    }
    if (!m_window->handle()) {
        m_refreshTimer.start(); // winId() would create the native window before Plasma has set it up
        return;
    }
    if (m_reading) {
        m_readAgain = true;
        return;
    }
    m_reading = true;
    const HMONITOR monitor = MonitorFromWindow(reinterpret_cast<HWND>(m_window->winId()), MONITOR_DEFAULTTONEAREST);
    QThreadPool::globalInstance()->start([guard = QPointer<WindowsWallpaper>(this), monitor] {
        const WallpaperState state = readState(monitor);
        QMetaObject::invokeMethod(
            qApp,
            [guard, state] {
                if (guard) {
                    guard->setState(state);
                }
            },
            Qt::QueuedConnection);
    });
}

void WindowsWallpaper::setState(const WallpaperState &state)
{
    m_reading = false;
    if (m_readAgain) {
        m_readAgain = false;
        m_refreshTimer.start();
    }
    if (m_state != state) {
        m_state = state;
        Q_EMIT changed();
    }
    if (!m_known) {
        m_known = true;
        Q_EMIT knownChanged();
    }
}

#include "moc_windowswallpaper.cpp"
