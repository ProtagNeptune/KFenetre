// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "geometry.h"

#include <QWidget>

#include <windows.h>

namespace kfenetre::wm
{

/// Shows where a window goes when the user lets go of it
class Outline : public QWidget
{
    Q_OBJECT

public:
    Outline();

    /// Right below `window`
    void show(const Rect &rect, HWND window);
    void hide();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Rect m_rect;
};

} // namespace kfenetre::wm
