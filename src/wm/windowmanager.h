// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "outline.h"
#include "quicktiles.h"
#include "tilelayout.h"
#include "window_win.h"
#include "wobbler_win.h"

#include <QObject>
#include <QTimer>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace kfenetre::wm
{

/// The tiles of one screen
struct ScreenTiles {
    TileLayout layout;
    QuickTiles quick;
    int padding = 4; ///< between the custom tiles, in pixels of a screen with a scale of 100 %
};

/// Knows which window is in which tile, and moves windows. Windows and Explorer do everything else. A window is only in a tile
/// as long as it is where this class has put it: if the user or its program moves it, maximizes it or hides it, it is free again.
class WindowManager : public QObject
{
    Q_OBJECT

public:
    explicit WindowManager(QObject *parent = nullptr);
    ~WindowManager() override;

    /// 0: windows do not wobble. Otherwise see SessionConfig::wobblyWindows().
    void setWobble(int level);

    void quickTile(unsigned tile);
    void customTile(Edge edge);
    void maximize();
    void minimize();
    void restore();
    void close();
    void keepAbove();
    void center();
    /// Moves the window until the next one or the edge of the screen
    void pack(Edge edge);
    void grow(Qt::Orientation orientation);
    void shrink(Qt::Orientation orientation);
    void switchWindow(Edge edge);
    void toScreen(Edge edge);
    void toNextScreen(bool forward);

    ScreenTiles &tiles(const std::wstring &screen);
    void saveTiles(const std::wstring &screen);
    /// Puts the windows of a screen in their tiles again after a change of the layout
    void arrange(const std::wstring &screen);

private:
    struct Tiled {
        DWORD thread = 0; ///< Windows uses the number of a closed window again
        std::wstring screen;
        unsigned quick = QuickNone; ///< otherwise `tile`
        int tile = 0;
        Rect placed; ///< where the window went, with its invisible borders
        Rect before; ///< its place before it was tiled
    };
    struct Drag {
        enum class Kind {
            Unknown,
            Move,
            Resize,
        };
        HWND window = nullptr;
        Kind kind = Kind::Unknown;
        Rect start;
        bool wasLarge = false; ///< maximized or snapped: its size changes when it is moved too
        bool atBorder = false;
        bool toTile = false; ///< Shift is down
    };

    static void CALLBACK eventProc(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);

    /// The tile a window is in now, or null
    Tiled *tiled(HWND window);
    void put(HWND window, const std::wstring &screen, unsigned quick, int tile);
    void place(HWND window, Tiled &entry);
    void forget(HWND window);
    void forgetClosed();
    void release(HWND window);
    Rect target(const Tiled &entry) const;
    const Screen *screen(const std::wstring &id) const;
    int screenOf(HWND window) const;
    void moveToScreen(HWND window, int to);
    std::vector<Rect> others(HWND window) const;

    void dragStarted(HWND window);
    void dragged();
    void dragEnded();
    void screensChanged();

    std::vector<Screen> m_screens;
    std::map<std::wstring, ScreenTiles> m_tiles;
    std::map<HWND, Tiled> m_tiled;
    Drag m_drag;
    QTimer m_dragTimer;
    QTimer m_screensTimer;
    Outline m_outline;
    std::unique_ptr<Wobbler> m_wobbler;
    int m_wobble = 0;
    HWINEVENTHOOK m_hook = nullptr;
    HWND m_listener = nullptr;
};

} // namespace kfenetre::wm
