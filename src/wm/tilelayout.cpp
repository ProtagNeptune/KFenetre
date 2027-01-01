// SPDX-License-Identifier: GPL-2.0-or-later
// Based on KWin: src/tiles/tile.cpp, customtile.cpp and tilemanager.cpp
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#include "tilelayout.h"

#include <utility>

namespace kfenetre::wm
{

namespace
{
using Tile = TileLayout::Tile;
using Direction = TileLayout::Direction;

constexpr double kSmallest = 0.15; ///< Smallest part of the screen, unless the tile is smaller already

double extent(const Rect &r, Direction along)
{
    return along == Direction::Horizontal ? r.width() : r.height();
}

/// How narrow or how low a tile can become, with all the tiles in it
double smallest(const Tile &tile, Direction along)
{
    if (!tile.isLayout() || tile.direction == Direction::Floating) {
        return std::min(kSmallest, extent(tile.geometry, along));
    }
    double result = 0;
    for (const auto &child : tile.tiles) {
        const double one = smallest(*child, along);
        result = tile.direction == along ? result + one : std::max(result, one);
    }
    return result;
}

void collectLeaves(const Tile &tile, std::vector<const Tile *> &out)
{
    for (const auto &child : tile.tiles) {
        if (!child->isLayout()) {
            out.push_back(child.get());
        }
        collectLeaves(*child, out);
    }
}

Tile *findIn(Tile &tile, int id)
{
    if (tile.id == id) {
        return &tile;
    }
    for (const auto &child : tile.tiles) {
        if (Tile *found = findIn(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

std::size_t indexOf(const Tile &tile)
{
    std::size_t i = 0;
    while (tile.parent->tiles[i].get() != &tile) {
        ++i;
    }
    return i;
}
} // namespace

TileLayout::TileLayout()
    : m_root(std::make_unique<Tile>())
{
    load(Preset::ThreeColumns); // what KWin starts with
}

const TileLayout::Tile *TileLayout::tile(int id) const
{
    return find(id);
}

TileLayout::Tile *TileLayout::find(int id) const
{
    return findIn(*m_root, id);
}

std::vector<const TileLayout::Tile *> TileLayout::leaves() const
{
    std::vector<const Tile *> result;
    collectLeaves(*m_root, result);
    return result;
}

TileLayout::Tile *TileLayout::append(Tile &parent, std::size_t position, const Rect &geometry, Direction direction)
{
    auto tile = std::make_unique<Tile>();
    tile->id = m_nextId++;
    tile->geometry = geometry;
    tile->direction = direction;
    tile->parent = &parent;
    Tile *const result = tile.get();
    parent.tiles.insert(parent.tiles.begin() + std::ptrdiff_t(std::min(position, parent.tiles.size())), std::move(tile));
    return result;
}

void TileLayout::clear(Direction direction)
{
    m_root->tiles.clear();
    m_root->direction = direction;
}

void TileLayout::load(Preset preset)
{
    clear(Direction::Horizontal);
    switch (preset) {
    case Preset::TwoColumns:
        add(0, 0.5, Direction::Horizontal);
        add(0, 0.5, Direction::Horizontal);
        break;
    case Preset::ThreeColumns:
        add(0, 0.25, Direction::Horizontal);
        add(0, 0.5, Direction::Horizontal);
        add(0, 0.25, Direction::Horizontal);
        break;
    case Preset::TwoColumnsSplit: {
        const int column = add(0, 0.4, Direction::Vertical);
        add(0, 0.6, Direction::Horizontal);
        add(column, 0.5, Direction::Horizontal);
        add(column, 0.5, Direction::Horizontal);
        break;
    }
    }
    finish();
}

int TileLayout::add(int parentId, double size, Direction direction)
{
    Tile *const parent = find(parentId);
    if (!parent || parent->direction == Direction::Floating) {
        return -1;
    }
    Rect free = parent->geometry;
    const bool horizontal = parent->direction == Direction::Horizontal;
    if (parent->isLayout()) {
        const Rect &last = parent->tiles.back()->geometry;
        (horizontal ? free.left : free.top) = horizontal ? last.right : last.bottom;
    }
    const double available = extent(free, parent->direction);
    if (!(size > 0) || available < 1e-6) {
        return -1;
    }
    (horizontal ? free.right : free.bottom) = (horizontal ? free.left : free.top) + std::min(size, available);
    return append(*parent, parent->tiles.size(), free, direction)->id;
}

int TileLayout::addFloating(int parentId, const Rect &geometry, Direction direction)
{
    Tile *const parent = find(parentId);
    if (!parent || parent->direction != Direction::Floating) {
        return -1;
    }
    const Rect &area = parent->geometry;
    const Rect inside{std::max(geometry.left, area.left), std::max(geometry.top, area.top), std::min(geometry.right, area.right), std::min(geometry.bottom, area.bottom)};
    if (!(inside.width() > 0) || !(inside.height() > 0)) {
        return -1;
    }
    return append(*parent, parent->tiles.size(), inside, direction)->id;
}

void TileLayout::finish()
{
    fit(*m_root, {0, 0, 1, 1});
}

/// Gives a tile a new size. Of the tiles in it, those at the borders that moved become larger or smaller.
void TileLayout::fit(Tile &tile, const Rect &geometry)
{
    tile.geometry = geometry;
    if (!tile.isLayout()) {
        return;
    }
    if (tile.direction == Direction::Floating) {
        for (const auto &child : tile.tiles) {
            const Rect &g = child->geometry;
            const double width = std::min(g.width(), geometry.width());
            const double height = std::min(g.height(), geometry.height());
            const double left = std::clamp(g.left, geometry.left, geometry.right - width);
            const double top = std::clamp(g.top, geometry.top, geometry.bottom - height);
            fit(*child, {left, top, left + width, top + height});
        }
        return;
    }
    const bool horizontal = tile.direction == Direction::Horizontal;
    const double end = horizontal ? geometry.right : geometry.bottom;
    std::vector<double> after(tile.tiles.size() + 1, 0); // what the tiles from here to the last one need
    for (std::size_t i = tile.tiles.size(); i-- > 0;) {
        after[i] = after[i + 1] + smallest(*tile.tiles[i], tile.direction);
    }
    double start = horizontal ? geometry.left : geometry.top;
    for (std::size_t i = 0; i < tile.tiles.size(); ++i) {
        Tile &child = *tile.tiles[i];
        const double least = after[i] - after[i + 1];
        const double wanted = horizontal ? child.geometry.right : child.geometry.bottom;
        double stop = i + 1 == tile.tiles.size() ? end : std::max(start + least, std::min(wanted, end - after[i + 1]));
        stop = std::min(std::max(stop, start), end);
        Rect g = geometry;
        (horizontal ? g.left : g.top) = start;
        (horizontal ? g.right : g.bottom) = stop;
        fit(child, g);
        start = stop;
    }
}

void TileLayout::split(int id, Direction direction)
{
    Tile *const tile = find(id);
    if (!tile) {
        return;
    }
    Tile *const parent = tile->parent;
    if (direction == Direction::Floating) {
        // On top of a tile, or next to the last floating one
        Tile &target = tile->isFloating() && !tile->isLayout() ? *parent : *tile;
        if (target.isLayout() && target.direction != Direction::Floating) {
            return;
        }
        target.direction = Direction::Floating;
        const Rect &last = target.isLayout() ? target.tiles.back()->geometry : target.geometry;
        const Rect &area = target.geometry;
        const double width = std::min(0.3, area.width());
        const double height = std::min(0.25, area.height());
        const double left = std::clamp(last.left + 0.05, area.left, area.right - width);
        const double top = std::clamp(last.top + 0.05, area.top, area.bottom - height);
        append(target, target.tiles.size(), {left, top, left + width, top + height}, Direction::Horizontal);
        return;
    }
    if (tile->isLayout()) {
        return;
    }
    Rect first = tile->geometry;
    Rect second = tile->geometry;
    if (direction == Direction::Horizontal) {
        first.right = second.left = tile->geometry.centerX();
    } else {
        first.bottom = second.top = tile->geometry.centerY();
    }
    if (parent && parent->direction != Direction::Floating && (parent->tiles.size() < 2 || parent->direction == direction)) {
        parent->direction = direction;
        tile->geometry = first;
        append(*parent, indexOf(*tile) + 1, second, Direction::Horizontal);
    } else {
        tile->direction = direction;
        append(*tile, 0, first, Direction::Horizontal);
        append(*tile, 1, second, Direction::Horizontal);
    }
}

void TileLayout::remove(int id)
{
    Tile *const tile = find(id);
    if (!tile || !tile->parent) {
        return;
    }
    Tile *const parent = tile->parent;
    const std::size_t index = indexOf(*tile);
    const Rect gone = tile->geometry;
    parent->tiles.erase(parent->tiles.begin() + std::ptrdiff_t(index));
    if (parent->direction != Direction::Floating && parent->isLayout()) {
        // The neighbours share the space
        const bool horizontal = parent->direction == Direction::Horizontal;
        Tile *const before = index > 0 ? parent->tiles[index - 1].get() : nullptr;
        Tile *const after = index < parent->tiles.size() ? parent->tiles[index].get() : nullptr;
        const double middle = horizontal ? gone.centerX() : gone.centerY();
        if (before) {
            Rect g = before->geometry;
            (horizontal ? g.right : g.bottom) = after ? middle : horizontal ? gone.right : gone.bottom;
            fit(*before, g);
        }
        if (after) {
            Rect g = after->geometry;
            (horizontal ? g.left : g.top) = before ? middle : horizontal ? gone.left : gone.top;
            fit(*after, g);
        }
    }
    if (parent->parent && parent->tiles.size() == 1 && parent->direction != Direction::Floating) {
        // A layout of one tile becomes that tile
        const std::unique_ptr<Tile> last = std::move(parent->tiles.front());
        parent->direction = last->direction;
        parent->tiles = std::move(last->tiles);
        for (const auto &child : parent->tiles) {
            child->parent = parent;
        }
    }
    if (!parent->isLayout() && parent->direction == Direction::Floating) {
        parent->direction = Direction::Horizontal;
    }
}

bool TileLayout::border(Tile *tile, Edge edge, Tile **mine, Tile **other) const
{
    const Direction along = edge == Edge::Left || edge == Edge::Right ? Direction::Horizontal : Direction::Vertical;
    const bool back = edge == Edge::Left || edge == Edge::Top;
    for (; tile->parent && tile->parent->direction != Direction::Floating; tile = tile->parent) {
        if (tile->parent->direction != along) {
            continue;
        }
        const auto &row = tile->parent->tiles;
        const std::size_t i = indexOf(*tile);
        if (back ? i > 0 : i + 1 < row.size()) {
            *mine = tile;
            *other = row[back ? i - 1 : i + 1].get();
            return true;
        }
    }
    return false;
}

bool TileLayout::canMoveEdge(int id, Edge edge) const
{
    Tile *const tile = find(id);
    Tile *mine = nullptr;
    Tile *other = nullptr;
    return tile && (tile->isFloating() || border(tile, edge, &mine, &other));
}

void TileLayout::moveEdge(int id, Edge edge, double position)
{
    Tile *const tile = find(id);
    if (!tile) {
        return;
    }
    const Direction along = edge == Edge::Left || edge == Edge::Right ? Direction::Horizontal : Direction::Vertical;
    const bool back = edge == Edge::Left || edge == Edge::Top;
    const auto side = [edge](Rect &r) -> double & {
        return edge == Edge::Left ? r.left : edge == Edge::Top ? r.top : edge == Edge::Right ? r.right : r.bottom;
    };
    Rect g = tile->geometry;
    if (tile->isFloating()) {
        const double least = smallest(*tile, along);
        Rect area = tile->parent->geometry;
        side(g) = back ? std::clamp(position, side(area), std::max(side(area), side(g) + extent(g, along) - least))
                       : std::clamp(position, std::min(side(area), side(g) - extent(g, along) + least), side(area));
        fit(*tile, g);
        return;
    }
    Tile *mine = nullptr;
    Tile *other = nullptr;
    if (!border(tile, edge, &mine, &other)) {
        return;
    }
    Tile &first = back ? *other : *mine;
    Tile &second = back ? *mine : *other;
    Rect a = first.geometry;
    Rect b = second.geometry;
    const bool horizontal = along == Direction::Horizontal;
    const double low = (horizontal ? a.left : a.top) + smallest(first, along);
    const double high = (horizontal ? b.right : b.bottom) - smallest(second, along);
    if (low > high) {
        return;
    }
    (horizontal ? a.right : a.bottom) = (horizontal ? b.left : b.top) = std::clamp(position, low, high);
    fit(first, a);
    fit(second, b);
}

void TileLayout::moveFloating(int id, double left, double top)
{
    Tile *const tile = find(id);
    if (!tile || !tile->isFloating()) {
        return;
    }
    const Rect &area = tile->parent->geometry;
    const Rect &g = tile->geometry;
    fit(*tile, g.movedTo(std::clamp(left, area.left, std::max(area.left, area.right - g.width())), std::clamp(top, area.top, std::max(area.top, area.bottom - g.height()))));
}

const TileLayout::Tile *TileLayout::pick(double x, double y, const Rect &area) const
{
    const Tile *best = nullptr;
    double nearest = 0;
    for (const Tile *tile : leaves()) {
        const Rect r = absoluteGeometry(tile->geometry, area);
        double distance = std::abs(r.centerX() - x) + std::abs(r.centerY() - y);
        if (!r.contains(x, y)) {
            distance += area.width() + area.height(); // one that has the point always wins
        }
        if (!best || distance < nearest) {
            best = tile;
            nearest = distance;
        }
    }
    return best;
}

const TileLayout::Tile *TileLayout::neighbour(int id, Edge edge) const
{
    Tile *const tile = find(id);
    Tile *mine = nullptr;
    Tile *other = nullptr;
    if (!tile || !border(tile, edge, &mine, &other)) {
        return nullptr;
    }
    // Of the tiles at this border, the one that is straight ahead
    const bool sideways = edge == Edge::Left || edge == Edge::Right;
    while (other->isLayout()) {
        const bool across = other->direction != (sideways ? Direction::Horizontal : Direction::Vertical);
        Tile *next = (across || edge == Edge::Right || edge == Edge::Bottom) ? other->tiles.front().get() : other->tiles.back().get();
        if (across) {
            const double center = sideways ? tile->geometry.centerY() : tile->geometry.centerX();
            for (const auto &child : other->tiles) {
                if ((sideways ? child->geometry.top : child->geometry.left) <= center) {
                    next = child.get();
                }
            }
        }
        other = next;
    }
    return other;
}

Rect absoluteGeometry(const Rect &geometry, const Rect &area)
{
    return {std::round(area.left + geometry.left * area.width()), std::round(area.top + geometry.top * area.height()),
            std::round(area.left + geometry.right * area.width()), std::round(area.top + geometry.bottom * area.height())};
}

namespace
{
constexpr double kAtEdge = 0.0001;

Rect margins(const Rect &geometry, double padding)
{
    return {geometry.left > kAtEdge ? padding / 2 : padding, geometry.top > kAtEdge ? padding / 2 : padding,
            geometry.right < 1 - kAtEdge ? padding / 2 : padding, geometry.bottom < 1 - kAtEdge ? padding / 2 : padding};
}
}

Rect windowGeometry(const Rect &geometry, const Rect &area, double padding)
{
    const Rect r = absoluteGeometry(geometry, area);
    const Rect m = margins(geometry, padding);
    return {std::round(r.left + m.left), std::round(r.top + m.top), std::round(r.right - m.right), std::round(r.bottom - m.bottom)};
}

Rect relativeGeometry(const Rect &window, const Rect &area, double padding, const Rect &before)
{
    const Rect m = margins(before, padding);
    return {(window.left - m.left - area.left) / area.width(), (window.top - m.top - area.top) / area.height(),
            (window.right + m.right - area.left) / area.width(), (window.bottom + m.bottom - area.top) / area.height()};
}

} // namespace kfenetre::wm
