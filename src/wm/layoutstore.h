// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "tilelayout.h"

#include <string>

namespace kfenetre::wm
{

/// The custom tiles of each screen are in %LOCALAPPDATA%\kfenetrerc, [Tiling][<screen>], in the format that KWin uses in kwinrc.
/// Leaves `layout` and `padding` as they are if nothing usable is saved.
void loadLayout(const std::wstring &screen, TileLayout &layout, int &padding);
void saveLayout(const std::wstring &screen, const TileLayout &layout, int padding);

} // namespace kfenetre::wm
