// SPDX-License-Identifier: GPL-2.0-or-later
// Based on KWin: src/tiles/tile.cpp, customtile.cpp and tilemanager.cpp
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#pragma once

#include "geometry.h"

#include <memory>
#include <vector>

namespace kfenetre::wm
{

/// The custom tiles of one screen: a tree, as in KWin. A tile is either empty and can hold windows, or it is a layout, which is
/// divided into other tiles next to each other, above each other, or floating. The root always stays.
/// Geometry is in parts of the free area of the screen, from 0 to 1.
class TileLayout
{
public:
    enum class Direction {
        Horizontal, ///< next to each other
        Vertical, ///< above each other
        Floating,
    };
    enum class Preset {
        TwoColumns,
        ThreeColumns,
        TwoColumnsSplit,
    };

    struct Tile {
        int id = 0;
        Rect geometry{0, 0, 1, 1};
        Direction direction = Direction::Horizontal; ///< of its own tiles
        Tile *parent = nullptr;
        std::vector<std::unique_ptr<Tile>> tiles;

        bool isLayout() const
        {
            return !tiles.empty();
        }
        bool isFloating() const
        {
            return parent && parent->direction == Direction::Floating;
        }
    };

    TileLayout();

    const Tile &root() const
    {
        return *m_root;
    }
    const Tile *tile(int id) const;
    /// All tiles that can hold windows. Empty if the root has not been divided.
    std::vector<const Tile *> leaves() const;

    void load(Preset preset);
    /// Starts again with an undivided root, for reading a saved layout with add().
    void clear(Direction direction);
    /// Adds a tile at the end of `parent`. In a row or a column, `size` is its part of the whole screen and the rest stays free
    /// for the next ones. finish() gives what is left to the last one.
    int add(int parent, double size, Direction direction);
    int addFloating(int parent, const Rect &geometry, Direction direction);
    void finish();

    /// Divides a tile in two. A floating tile is added on top instead.
    void split(int id, Direction direction);
    void remove(int id);
    /// Moves one side of a tile. Its neighbour gives or takes the space. Nothing happens at the edge of the screen.
    void moveEdge(int id, Edge edge, double position);
    /// Whether a side can be moved
    bool canMoveEdge(int id, Edge edge) const;
    void moveFloating(int id, double left, double top);

    /// The tile at a point, or else the nearest one. Where tiles overlap, the one whose center is nearer. `area` is the free area
    /// of the screen in pixels. Null if the root has not been divided.
    const Tile *pick(double x, double y, const Rect &area) const;
    /// The tile to go to from this one, or null at the edge of the screen
    const Tile *neighbour(int id, Edge edge) const;

private:
    Tile *find(int id) const;
    Tile *append(Tile &parent, std::size_t position, const Rect &geometry, Direction direction);
    void fit(Tile &tile, const Rect &geometry);
    /// The tile in a row or column whose border this side is, going up from `tile`, and the one on the other side of it
    bool border(Tile *tile, Edge edge, Tile **mine, Tile **other) const;

    std::unique_ptr<Tile> m_root;
    int m_nextId = 1;
};

/// The place of a tile on the screen, in whole pixels
Rect absoluteGeometry(const Rect &geometry, const Rect &area);
/// The same for the window in it: the whole padding at the edges of the screen, and half of it between two tiles
Rect windowGeometry(const Rect &geometry, const Rect &area, double padding);
/// The opposite of windowGeometry()
Rect relativeGeometry(const Rect &window, const Rect &area, double padding, const Rect &before);

} // namespace kfenetre::wm
