// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace kfenetre
{

/// Hybrid: the Windows taskbar stays, next to the panel of Plasma. Hidden: the Windows taskbar is hidden.
/// Explorer keeps running in both.
enum class Mode {
    Hybrid,
    Hidden,
};

/// Parses the value of KFENETRE_MODE ("hybrid" / "hidden", case-insensitive).
/// Anything else (including empty) yields Hybrid, the safe default.
Mode parseMode(const std::string &value);

const char *modeName(Mode mode);

/// Reads KFENETRE_MODE from the process environment.
Mode currentMode();

inline bool isHiddenMode()
{
    return currentMode() == Mode::Hidden;
}

} // namespace kfenetre
