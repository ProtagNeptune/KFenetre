// SPDX-License-Identifier: GPL-2.0-or-later
// Made after the tile editor of KWin: src/plugins/tileseditor
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#pragma once

#include "windowmanager.h"

#include <QHash>
#include <QObject>
#include <QWidget>

#include <memory>
#include <vector>

class QBoxLayout;

namespace kfenetre::wm
{

/// The tiles of one screen on top of everything, with the buttons to divide and remove them
class EditorWindow : public QWidget
{
    Q_OBJECT

public:
    EditorWindow(WindowManager &manager, const Screen &screen);

    void open(bool active);

Q_SIGNALS:
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Handle {
        int tile = -1;
        Edge edge = Edge::Left;
        bool whole = false; ///< a floating tile that moves
    };
    struct Panel {
        QWidget *widget = nullptr;
        QBoxLayout *buttons = nullptr;
    };

    Rect area() const;
    QRectF frame(const TileLayout::Tile &tile) const;
    Handle handleAt(const QPointF &position) const;
    void setPointer(const Handle &handle);
    Panel makePanel(const TileLayout::Tile &tile);
    void makeToolbar();
    /// Shows the panels at the places of the tiles
    void sync();
    /// After a change of the tiles: also moves the windows in them and saves it
    void changed();

    WindowManager &m_manager;
    const Screen m_screen;
    ScreenTiles &m_tiles;
    QHash<int, Panel> m_panels;
    QWidget *m_toolbar = nullptr;
    Handle m_held;
    bool m_pressed = false;
    QPointF m_last;
};

/// Opens an EditorWindow on each screen, and closes all of them together
class TileEditor : public QObject
{
    Q_OBJECT

public:
    explicit TileEditor(WindowManager &manager);

    void toggle();

private:
    void close();

    WindowManager &m_manager;
    std::vector<std::unique_ptr<EditorWindow>> m_windows;
};

} // namespace kfenetre::wm
