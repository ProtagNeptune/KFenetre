// SPDX-License-Identifier: GPL-2.0-or-later
// What the shortcuts do follows KWin: src/window.cpp, src/placement.cpp and src/useractions.cpp
#include "windowmanager.h"

#include "layoutstore.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace kfenetre::wm
{

namespace
{
WindowManager *g_manager = nullptr;
QTimer *g_screensTimer = nullptr;

/// Programs such as a terminal change their size by a few pixels to fit their text
bool isNear(const Rect &a, const Rect &b)
{
    constexpr double few = 2;
    return std::abs(a.left - b.left) <= few && std::abs(a.top - b.top) <= few && std::abs(a.right - b.right) <= few && std::abs(a.bottom - b.bottom) <= few;
}

bool sameSize(const Rect &a, const Rect &b)
{
    return a.width() == b.width() && a.height() == b.height();
}

bool isLarge(HWND window)
{
    return IsZoomed(window) || isSnapped(window);
}

POINT pointer()
{
    POINT p{};
    GetCursorPos(&p);
    return p;
}

/// A hidden window: Windows only tells windows about changes of the screens, the taskbar and the panels.
LRESULT CALLBACK listenerProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (g_screensTimer && (message == WM_DISPLAYCHANGE || (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA))) {
        g_screensTimer->start(); // once for a group of changes
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

std::vector<Rect> areas(const std::vector<Screen> &screens)
{
    std::vector<Rect> result;
    for (const Screen &screen : screens) {
        result.push_back(screen.area);
    }
    return result;
}

Rect inside(Rect r, const Rect &area)
{
    const double width = std::min(r.width(), area.width());
    const double height = std::min(r.height(), area.height());
    const double left = std::clamp(r.left, area.left, area.right - width);
    const double top = std::clamp(r.top, area.top, area.bottom - height);
    return {left, top, left + width, top + height};
}
} // namespace

WindowManager::WindowManager(QObject *parent)
    : QObject(parent)
    , m_screens(screens())
{
    g_manager = this;
    g_screensTimer = &m_screensTimer;
    m_screensTimer.setSingleShot(true);
    m_screensTimer.setInterval(300);
    connect(&m_screensTimer, &QTimer::timeout, this, &WindowManager::screensChanged);
    m_dragTimer.setInterval(16);
    connect(&m_dragTimer, &QTimer::timeout, this, &WindowManager::dragged);

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = listenerProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"KFenetreWindowManager";
    RegisterClassW(&windowClass);
    m_listener = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, windowClass.hInstance, nullptr);
    m_hook = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, eventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}

WindowManager::~WindowManager()
{
    if (m_hook) {
        UnhookWinEvent(m_hook);
    }
    if (m_listener) {
        DestroyWindow(m_listener);
    }
    g_screensTimer = nullptr;
    g_manager = nullptr;
}

void WindowManager::setWobble(int level)
{
    if (level != m_wobble) {
        m_wobble = level;
        m_wobbler.reset(); // before the new one: it may still show a window
        if (level > 0) {
            m_wobbler = std::make_unique<Wobbler>(level);
        }
    }
}

// ---- tiles -----------------------------------------------------------------------------------------------------------

const Screen *WindowManager::screen(const std::wstring &id) const
{
    const auto it = std::find_if(m_screens.begin(), m_screens.end(), [&id](const Screen &s) {
        return s.id == id;
    });
    return it == m_screens.end() ? nullptr : &*it;
}

int WindowManager::screenOf(HWND window) const
{
    const Rect r = visibleRect(window);
    return screenAt(m_screens, r.centerX(), r.centerY());
}

ScreenTiles &WindowManager::tiles(const std::wstring &screen)
{
    auto it = m_tiles.find(screen);
    if (it == m_tiles.end()) {
        it = m_tiles.emplace(screen, ScreenTiles()).first;
        loadLayout(screen, it->second.layout, it->second.padding);
    }
    return it->second;
}

void WindowManager::saveTiles(const std::wstring &screen)
{
    const ScreenTiles &t = tiles(screen);
    saveLayout(screen, t.layout, t.padding);
}

WindowManager::Tiled *WindowManager::tiled(HWND window)
{
    const auto it = m_tiled.find(window);
    if (it == m_tiled.end() || isLarge(window) || !isNear(outerRect(window), it->second.placed)) {
        return nullptr;
    }
    return &it->second;
}

Rect WindowManager::target(const Tiled &entry) const
{
    const Screen *const on = screen(entry.screen);
    const auto it = m_tiles.find(entry.screen);
    if (!on || it == m_tiles.end()) {
        return {};
    }
    if (entry.quick != QuickNone) {
        return absoluteGeometry(it->second.quick.geometry(entry.quick), on->free);
    }
    const TileLayout::Tile *const tile = it->second.layout.tile(entry.tile);
    return tile ? windowGeometry(tile->geometry, on->free, std::round(it->second.padding * on->scale)) : Rect{};
}

void WindowManager::place(HWND window, Tiled &entry)
{
    const Rect rect = target(entry);
    if (rect.width() > 0 && rect.height() > 0) {
        setVisibleRect(window, rect);
        entry.placed = outerRect(window);
    }
}

void WindowManager::put(HWND window, const std::wstring &screen, unsigned quick, int tile)
{
    forgetClosed();
    tiles(screen); // loads them
    const auto known = m_tiled.find(window);
    if (isLarge(window)) {
        makeNormal(window);
    }
    const Rect now = outerRect(window);
    Tiled entry;
    entry.thread = GetWindowThreadProcessId(window, nullptr);
    entry.screen = screen;
    entry.quick = quick;
    entry.tile = tile;
    entry.before = known != m_tiled.end() && isNear(now, known->second.placed) ? known->second.before : now;
    place(window, entry);
    m_tiled[window] = entry;
    forgetClosed(); // the tile it came from may be unused now
}

void WindowManager::forget(HWND window)
{
    if (m_tiled.erase(window) > 0) {
        forgetClosed();
    }
}

void WindowManager::forgetClosed()
{
    std::map<std::wstring, std::vector<unsigned>> used;
    for (auto it = m_tiled.begin(); it != m_tiled.end();) {
        if (!IsWindow(it->first) || GetWindowThreadProcessId(it->first, nullptr) != it->second.thread) {
            it = m_tiled.erase(it);
            continue;
        }
        // One that is free again does not hold the size of a half, but a minimized or maximized one can come back to its tile
        if (it->second.quick != QuickNone && (IsIconic(it->first) || isLarge(it->first) || isNear(outerRect(it->first), it->second.placed))) {
            used[it->second.screen].push_back(it->second.quick);
        }
        ++it;
    }
    for (auto &[id, screenTiles] : m_tiles) {
        screenTiles.quick.resetUnused(used[id]);
    }
}

/// Takes a window out of its tile and gives it back the size and the place it had
void WindowManager::release(HWND window)
{
    const Tiled *const entry = tiled(window);
    if (!entry) {
        return;
    }
    Rect back = entry->before;
    const int from = screenAt(m_screens, back.centerX(), back.centerY());
    const int to = screenOf(window);
    if (from >= 0 && to >= 0 && from != to) { // it was tiled on another screen
        const Rect &a = m_screens[std::size_t(from)].free;
        const Rect &b = m_screens[std::size_t(to)].free;
        back = inside(back.movedTo(back.left - a.left + b.left, back.top - a.top + b.top), b);
    } else if (to >= 0 && !m_screens[std::size_t(to)].area.contains(back.centerX(), back.centerY())) {
        back = inside(back, m_screens[std::size_t(to)].free); // the screen it was on is gone
    }
    setOuterRect(window, back);
    forget(window);
}

void WindowManager::arrange(const std::wstring &id)
{
    const Screen *const on = screen(id);
    if (!on) {
        return;
    }
    const TileLayout &layout = tiles(id).layout;
    for (auto &[window, entry] : m_tiled) {
        if (entry.screen != id || IsIconic(window) || isLarge(window) || !isNear(outerRect(window), entry.placed)) {
            continue;
        }
        if (entry.quick == QuickNone) {
            const TileLayout::Tile *tile = layout.tile(entry.tile);
            if (!tile || tile->isLayout()) { // removed or divided
                const Rect r = visibleRect(window);
                tile = layout.pick(r.centerX(), r.centerY(), on->free);
                if (!tile) {
                    continue;
                }
                entry.tile = tile->id;
            }
        }
        place(window, entry);
    }
}

void WindowManager::screensChanged()
{
    const std::vector<Screen> before = std::exchange(m_screens, screens());
    for (const Screen &now : m_screens) {
        const auto old = std::find_if(before.begin(), before.end(), [&now](const Screen &s) {
            return s.id == now.id;
        });
        if (old != before.end() && old->free == now.free && old->scale == now.scale) {
            continue;
        }
        // With another resolution, Windows may have moved the windows already to keep them on the screen. If only the free area
        // changed, those that are not in their place are free.
        const bool moved = old == before.end() || !(old->area == now.area) || old->scale != now.scale;
        for (auto &[window, entry] : m_tiled) {
            if (entry.screen == now.id && IsWindow(window) && !IsIconic(window) && !isLarge(window) && (moved || isNear(outerRect(window), entry.placed))) {
                place(window, entry);
            }
        }
    }
}

// ---- shortcuts -------------------------------------------------------------------------------------------------------

void WindowManager::quickTile(unsigned wanted)
{
    const HWND window = activeWindow();
    int at = window ? screenOf(window) : -1;
    if (at < 0 || !isResizable(window)) {
        return;
    }
    const Tiled *const entry = tiled(window);
    const unsigned current = entry ? entry->quick : unsigned(QuickNone);
    unsigned tile = combinedQuickTile(wanted, current);
    if (current != QuickNone && tile == current) {
        // Already there: on to the next screen in this direction, at its near side
        const std::vector<Rect> all = areas(m_screens);
        int next = at;
        if (wanted & (QuickLeft | QuickRight)) {
            next = screenInDirection(all, next, wanted & QuickLeft ? Edge::Left : Edge::Right);
            if (next != at) {
                tile ^= QuickLeft | QuickRight;
            }
        }
        if (wanted & (QuickTop | QuickBottom)) {
            const int vertical = screenInDirection(all, next, wanted & QuickTop ? Edge::Top : Edge::Bottom);
            if (vertical != next) {
                tile ^= QuickTop | QuickBottom;
            }
            next = vertical;
        }
        if (next == at) {
            return;
        }
        at = next;
    }
    put(window, m_screens[std::size_t(at)].id, tile, 0);
}

void WindowManager::customTile(Edge edge)
{
    const HWND window = activeWindow();
    const int at = window ? screenOf(window) : -1;
    if (at < 0 || !isResizable(window)) {
        return;
    }
    const Screen &on = m_screens[std::size_t(at)];
    const TileLayout &layout = tiles(on.id).layout;
    const Tiled *const entry = tiled(window);
    const TileLayout::Tile *tile = nullptr;
    if (entry && entry->quick == QuickNone && entry->screen == on.id && layout.tile(entry->tile)) {
        tile = layout.neighbour(entry->tile, edge);
    } else {
        const Rect r = visibleRect(window);
        tile = layout.pick(r.centerX(), r.centerY(), on.free);
    }
    if (tile) {
        put(window, on.id, QuickNone, tile->id);
    }
}

void WindowManager::maximize()
{
    const HWND window = activeWindow();
    if (!window) {
        return;
    }
    if (IsZoomed(window)) {
        PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0);
    } else if (GetWindowLongPtrW(window, GWL_STYLE) & WS_MAXIMIZEBOX) {
        PostMessageW(window, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
    }
}

void WindowManager::minimize()
{
    const HWND window = activeWindow();
    if (window && (GetWindowLongPtrW(window, GWL_STYLE) & WS_MINIMIZEBOX)) {
        PostMessageW(window, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    }
}

void WindowManager::restore()
{
    const HWND window = activeWindow();
    if (!window) {
        return;
    }
    if (tiled(window)) {
        release(window);
    } else if (IsZoomed(window)) {
        PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0);
    } else if (isSnapped(window)) {
        makeNormal(window);
    }
}

void WindowManager::close()
{
    if (const HWND window = activeWindow()) {
        PostMessageW(window, WM_SYSCOMMAND, SC_CLOSE, 0);
    }
}

void WindowManager::keepAbove()
{
    if (const HWND window = activeWindow()) {
        const bool above = (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        SetWindowPos(window, above ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void WindowManager::center()
{
    const HWND window = activeWindow();
    const int at = window && !isLarge(window) ? screenOf(window) : -1;
    if (at < 0) {
        return;
    }
    const Rect &area = m_screens[std::size_t(at)].free;
    const Rect r = visibleRect(window);
    forget(window);
    setVisibleRect(window, r.movedTo(std::round(area.centerX() - r.width() / 2), std::round(area.centerY() - r.height() / 2)));
}

std::vector<Rect> WindowManager::others(HWND window) const
{
    std::vector<Rect> result;
    for (const HWND other : visibleWindows()) {
        if (other != window && !IsZoomed(other)) {
            result.push_back(visibleRect(other));
        }
    }
    return result;
}

void WindowManager::pack(Edge edge)
{
    const HWND window = activeWindow();
    int at = window && !isLarge(window) ? screenOf(window) : -1;
    if (at < 0) {
        return;
    }
    Rect r = visibleRect(window);
    const Rect &area = m_screens[std::size_t(at)].free;
    const bool atEdge = edge == Edge::Left ? r.left <= area.left : edge == Edge::Top ? r.top <= area.top : edge == Edge::Right ? r.right >= area.right : r.bottom >= area.bottom;
    if (atEdge) {
        at = screenInDirection(areas(m_screens), at, edge);
    }
    const double side = edge == Edge::Left ? r.left : edge == Edge::Top ? r.top : edge == Edge::Right ? r.right : r.bottom;
    const double by = stopInDirection(others(window), r, side, edge, m_screens[std::size_t(at)].free, true) - side;
    forget(window);
    if (by != 0) {
        const bool sideways = edge == Edge::Left || edge == Edge::Right;
        setVisibleRect(window, r.movedTo(r.left + (sideways ? by : 0), r.top + (sideways ? 0 : by)));
    }
}

void WindowManager::grow(Qt::Orientation orientation)
{
    const HWND window = activeWindow();
    const int at = window && !isLarge(window) && isResizable(window) ? screenOf(window) : -1;
    if (at < 0) {
        return;
    }
    const Rect &area = m_screens[std::size_t(at)].free;
    Rect r = visibleRect(window);
    if (orientation == Qt::Horizontal) {
        r.right = stopInDirection(others(window), r, r.right, Edge::Right, area, true);
    } else {
        r.bottom = stopInDirection(others(window), r, r.bottom, Edge::Bottom, area, true);
    }
    forget(window);
    setVisibleRect(window, r);
}

void WindowManager::shrink(Qt::Orientation orientation)
{
    const HWND window = activeWindow();
    const int at = window && !isLarge(window) && isResizable(window) ? screenOf(window) : -1;
    if (at < 0) {
        return;
    }
    const Rect &area = m_screens[std::size_t(at)].free;
    Rect r = visibleRect(window);
    if (orientation == Qt::Horizontal) {
        r.right = stopInDirection(others(window), r, r.right, Edge::Left, area, false);
    } else {
        r.bottom = stopInDirection(others(window), r, r.bottom, Edge::Top, area, false);
    }
    if (r.width() > 20 && r.height() > 20) {
        forget(window);
        setVisibleRect(window, r);
    }
}

void WindowManager::switchWindow(Edge edge)
{
    const HWND window = activeWindow();
    if (!window) {
        return;
    }
    std::vector<HWND> windows = visibleWindows();
    windows.erase(std::remove(windows.begin(), windows.end(), window), windows.end());
    std::vector<Rect> places;
    for (const HWND other : windows) {
        places.push_back(visibleRect(other));
    }
    const Rect desktop{double(GetSystemMetrics(SM_XVIRTUALSCREEN)), double(GetSystemMetrics(SM_YVIRTUALSCREEN)),
                       double(GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN)),
                       double(GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN))};
    const int found = windowInDirection(places, visibleRect(window), edge, desktop);
    if (found >= 0) {
        activate(windows[std::size_t(found)]);
    }
}

void WindowManager::toScreen(Edge edge)
{
    if (const HWND window = activeWindow()) {
        const int at = screenOf(window);
        if (at >= 0) {
            moveToScreen(window, screenInDirection(areas(m_screens), at, edge));
        }
    }
}

void WindowManager::toNextScreen(bool forward)
{
    if (const HWND window = activeWindow()) {
        const int at = screenOf(window);
        if (at >= 0) {
            moveToScreen(window, nextScreen(areas(m_screens), at, forward));
        }
    }
}

void WindowManager::moveToScreen(HWND window, int to)
{
    const int from = screenOf(window);
    if (from == to) {
        return;
    }
    const Screen &target = m_screens[std::size_t(to)];
    if (const Tiled *const entry = tiled(window)) {
        if (entry->quick != QuickNone) {
            put(window, target.id, entry->quick, 0); // the same half or quarter there
            return;
        }
        forget(window);
    }
    const bool maximized = IsZoomed(window);
    if (isLarge(window)) {
        makeNormal(window);
    }
    // At the same place on the other screen, as far as it fits
    const Rect &a = m_screens[std::size_t(from)].free;
    const Rect &b = target.free;
    const auto moved = [&](const Rect &r) {
        const auto part = [](double start, double free) {
            return free > 0 ? std::clamp(start / free, 0.0, 1.0) : 0.0;
        };
        return inside(r.movedTo(std::round(b.left + part(r.left - a.left, a.width() - r.width()) * std::max(0.0, b.width() - r.width())),
                                std::round(b.top + part(r.top - a.top, a.height() - r.height()) * std::max(0.0, b.height() - r.height()))),
                      b);
    };
    const Rect r = visibleRect(window);
    const Rect first = moved(r);
    const Rect outer = outerRect(window);
    // First only the place: with another scale there, the program then changes the size itself
    setOuterRect(window, outer.movedTo(first.left - (r.left - outer.left), first.top - (r.top - outer.top)));
    setVisibleRect(window, inside(visibleRect(window), b));
    if (maximized) {
        ShowWindowAsync(window, SW_MAXIMIZE);
    }
}

// ---- mouse -----------------------------------------------------------------------------------------------------------

void CALLBACK WindowManager::eventProc(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG, DWORD, DWORD)
{
    if (!g_manager || object != OBJID_WINDOW) {
        return;
    }
    if (event == EVENT_SYSTEM_MOVESIZESTART) {
        g_manager->dragStarted(window);
    } else if (event == EVENT_SYSTEM_MOVESIZEEND && g_manager->m_drag.window == window) {
        g_manager->dragEnded();
    }
}

void WindowManager::dragStarted(HWND window)
{
    m_drag = {};
    if (!isNormalWindow(window)) {
        return;
    }
    m_drag.window = window;
    m_drag.start = outerRect(window);
    m_drag.wasLarge = isLarge(window);
    if (m_drag.wasLarge) {
        const POINT p = pointer();
        DWORD_PTR part = HTCAPTION;
        SendMessageTimeoutW(window, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &part);
        m_drag.atBorder = part >= HTLEFT && part <= HTBOTTOMRIGHT;
    }
    m_dragTimer.start();
}

void WindowManager::dragged()
{
    const HWND window = m_drag.window;
    if (!window || !IsWindow(window)) {
        m_dragTimer.stop();
        m_outline.hide();
        m_drag = {};
        return;
    }
    if (m_drag.kind == Drag::Kind::Unknown) {
        const Rect now = outerRect(window);
        if (now == m_drag.start) {
            return;
        }
        const bool move = m_drag.wasLarge ? !m_drag.atBorder : sameSize(now, m_drag.start);
        m_drag.kind = move ? Drag::Kind::Move : Drag::Kind::Resize;
        if (move && m_wobbler) {
            m_wobbler->start(window);
        }
    }
    if (m_drag.kind != Drag::Kind::Move || !isResizable(window)) {
        return;
    }
    m_drag.toTile = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const POINT p = pointer();
    const int at = m_drag.toTile ? screenAt(m_screens, p.x, p.y) : -1;
    const TileLayout::Tile *tile = nullptr;
    if (at >= 0) {
        const Screen &on = m_screens[std::size_t(at)];
        ScreenTiles &t = tiles(on.id);
        tile = t.layout.pick(p.x, p.y, on.free);
        if (tile) {
            m_outline.show(windowGeometry(tile->geometry, on.free, std::round(t.padding * on.scale)), window);
        }
    }
    if (!tile) {
        m_outline.hide();
    }
}

void WindowManager::dragEnded()
{
    dragged(); // the last state of Shift and the pointer
    m_dragTimer.stop();
    m_outline.hide();
    const Drag drag = std::exchange(m_drag, Drag{});
    const HWND window = drag.window;
    if (m_wobbler) {
        m_wobbler->release(window);
    }
    const auto it = m_tiled.find(window);
    if (!window || drag.kind == Drag::Kind::Unknown) {
        return;
    }
    const bool wasTiled = it != m_tiled.end() && !drag.wasLarge && isNear(drag.start, it->second.placed);

    if (drag.kind == Drag::Kind::Resize) {
        if (!wasTiled || isLarge(window)) {
            forget(window);
            return;
        }
        // The neighbours get the rest of the space
        Tiled &entry = it->second;
        const std::wstring id = entry.screen;
        const Screen *const on = screen(id);
        if (!on) {
            forget(window);
            return;
        }
        ScreenTiles &t = tiles(id);
        const Rect visible = visibleRect(window);
        const Rect outer = outerRect(window);
        bool stays = true;
        if (entry.quick != QuickNone) {
            stays = t.quick.resize(entry.quick, relativeGeometry(visible, on->free, 0, t.quick.geometry(entry.quick)));
        } else if (const TileLayout::Tile *const tile = t.layout.tile(entry.tile)) {
            const Rect wanted = relativeGeometry(visible, on->free, std::round(t.padding * on->scale), tile->geometry);
            const std::pair<Edge, double> sides[] = {{Edge::Left, wanted.left}, {Edge::Top, wanted.top}, {Edge::Right, wanted.right}, {Edge::Bottom, wanted.bottom}};
            const bool changed[] = {outer.left != drag.start.left, outer.top != drag.start.top, outer.right != drag.start.right, outer.bottom != drag.start.bottom};
            for (int i = 0; i < 4; ++i) {
                stays = stays && (!changed[i] || t.layout.canMoveEdge(entry.tile, sides[i].first));
            }
            for (int i = 0; stays && i < 4; ++i) {
                if (changed[i]) {
                    t.layout.moveEdge(entry.tile, sides[i].first, sides[i].second);
                }
            }
            if (stays) {
                saveTiles(id);
            }
        }
        if (!stays) {
            forget(window); // a side at the edge of the screen was moved: the window is free and keeps this size
            return;
        }
        entry.placed = outer;
        arrange(id);
        return;
    }

    if (drag.toTile && isResizable(window)) {
        const POINT p = pointer();
        const int at = screenAt(m_screens, p.x, p.y);
        if (at >= 0) {
            const Screen &on = m_screens[std::size_t(at)];
            if (const TileLayout::Tile *const tile = tiles(on.id).layout.pick(p.x, p.y, on.free)) {
                const Rect before = wasTiled ? it->second.before : Rect{};
                put(window, on.id, QuickNone, tile->id);
                if (wasTiled) {
                    m_tiled[window].before = before; // the size from before the first tile
                }
                return;
            }
        }
    }
    if (wasTiled && !isLarge(window)) {
        // Out of its tile: the size from before, under the pointer
        const Rect before = it->second.before;
        const Rect now = outerRect(window);
        const POINT p = pointer();
        const double part = now.width() > 0 ? std::clamp((p.x - now.left) / now.width(), 0.0, 1.0) : 0;
        setOuterRect(window, before.movedTo(std::round(p.x - part * before.width()), now.top));
    }
    forget(window);
}

} // namespace kfenetre::wm
