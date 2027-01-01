// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "tileeditor.h"
#include "windowmanager.h"

#include <QAction>
#include <QObject>

namespace kfenetre::wm
{

/// The window shortcuts of KWin, with the same names and default keys, so that System Settings and saved settings of KDE know
/// them. They belong to this program as long as the object exists; then Windows gets its keys back.
class Shortcuts : public QObject
{
    Q_OBJECT

public:
    Shortcuts(WindowManager &manager, TileEditor &editor);

private:
    template<typename Slot>
    void add(const char *name, const QString &text, const QKeySequence &keys, bool repeats, Slot slot);
};

} // namespace kfenetre::wm
