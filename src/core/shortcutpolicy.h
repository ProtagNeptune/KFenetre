// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "mode.h"

namespace kfenetre
{

/// Key codes and modifiers with the values of Qt::Key and Qt::KeyboardModifier, so that this code and its tests do
/// not need Qt. A chord is one key plus its modifiers in one int, like QKeyCombination::toCombined().
/// kfenetre-globalaccel checks at compile time that the values match Qt's.
namespace keys
{
constexpr int Shift = 0x02000000;
constexpr int Control = 0x04000000;
constexpr int Alt = 0x08000000;
constexpr int Meta = 0x10000000; ///< The Windows key held down
constexpr int Modifiers = Shift | Control | Alt | Meta;

constexpr int FirstSpecial = 0x01000000; ///< Keys below this one produce a character
constexpr int Escape = 0x01000000;
constexpr int Tab = 0x01000001;
constexpr int Return = 0x01000004;
constexpr int Delete = 0x01000007;
constexpr int Pause = 0x01000008;
constexpr int Print = 0x01000009;
constexpr int Home = 0x01000010;
constexpr int Left = 0x01000012;
constexpr int Up = 0x01000013;
constexpr int Right = 0x01000014;
constexpr int Down = 0x01000015;
constexpr int MetaKey = 0x01000022; ///< The Windows key as a key: tapped on its own
constexpr int F4 = 0x01000033;
}

/// True for combinations that belong to Windows: a *default* shortcut of Plasma on one of them does not become active
/// by itself. It stays listed in System Settings, where the user can switch it on.
///
/// Windows keeps snapping, desktops, Task View, lock, clipboard history, emoji, screenshots, search, quick settings,
/// notifications, Run, the Win+X menu and the magnifier in both modes, because nothing in Plasma replaces them here.
/// Files (Win+E), settings (Win+I) and the window menu (Alt+Space) go to Plasma in Hidden Mode only.
/// Win alone, Win+1 to Win+0 (task manager) and Win+Q (activities; Win+S also searches) always go to Plasma.
inline bool belongsToWindows(int chord, Mode mode)
{
    const int mods = chord & keys::Modifiers;
    const int key = chord & ~keys::Modifiers;
    const bool replace = mode == Mode::Hidden;

    if (key == keys::Print) {
        return true; // Snipping Tool, with any modifiers
    }
    switch (mods) {
    case keys::Meta:
        switch (key) {
        case 'E':
        case 'I':
            return !replace;
        case 'Q':
            return false;
        case '.':
        case ',':
        case ';':
        case '+':
        case '=':
        case '-':
        case ' ':
        case keys::Tab:
        case keys::Escape:
        case keys::Home:
        case keys::Pause:
        case keys::Left:
        case keys::Right:
        case keys::Up:
        case keys::Down:
            return true;
        default:
            return key >= 'A' && key <= 'Z'; // nearly every letter has a meaning in Windows
        }
    case keys::Meta | keys::Shift:
        return key == 'S' || key == 'V' || key == 'C' || key == 'R' || key == 'M' || key == keys::Tab || key == ' '
            || (key >= keys::Left && key <= keys::Down);
    case keys::Meta | keys::Control:
        return key == 'D' || key == 'Q' || key == 'V' || key == 'S' || key == 'C' || key == 'M' || key == 'O' || key == keys::F4 || key == keys::Return
            || (key >= keys::Left && key <= keys::Down);
    case keys::Alt:
        return key == keys::Tab || key == keys::Escape || key == keys::F4 || (key == ' ' && !replace);
    case keys::Alt | keys::Shift:
    case keys::Alt | keys::Control:
        return key == keys::Tab || key == keys::Escape || key == keys::Delete;
    case keys::Control:
    case keys::Control | keys::Shift:
        return key == keys::Escape; // Start menu, Task Manager
    default:
        return false;
    }
}

/// The combinations of Windows that kfenetre-wm replaces while it is switched on: snapping, moving a window to the next screen,
/// and Win+T (the buttons of the Windows taskbar), which opens the tile editor as in KWin.
inline bool belongsToWindowManager(int chord)
{
    const int mods = chord & keys::Modifiers;
    const int key = chord & ~keys::Modifiers;
    if (mods == keys::Meta) {
        return key == 'T' || (key >= keys::Left && key <= keys::Down);
    }
    return mods == (keys::Meta | keys::Shift) && (key == keys::Left || key == keys::Right);
}

} // namespace kfenetre
