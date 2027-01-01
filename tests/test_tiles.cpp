// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "quicktiles.h"
#include "tilelayout.h"

using namespace kfenetre::wm;
using Direction = TileLayout::Direction;
using Preset = TileLayout::Preset;

namespace
{
bool close(double a, double b)
{
    return std::abs(a - b) < 0.0001;
}

bool same(const Rect &a, const Rect &b)
{
    return close(a.left, b.left) && close(a.top, b.top) && close(a.right, b.right) && close(a.bottom, b.bottom);
}

/// Whether the tiles fill the screen without a gap or an overlap
bool fills(const TileLayout &layout)
{
    double sum = 0;
    for (const TileLayout::Tile *tile : layout.leaves()) {
        const Rect &g = tile->geometry;
        if (g.width() <= 0 || g.height() <= 0 || g.left < -0.0001 || g.top < -0.0001 || g.right > 1.0001 || g.bottom > 1.0001) {
            return false;
        }
        sum += g.width() * g.height();
    }
    return close(sum, 1);
}

void quickTiles()
{
    CHECK(combinedQuickTile(QuickLeft, QuickNone) == QuickLeft);
    CHECK(combinedQuickTile(QuickTop, QuickLeft) == (QuickTop | QuickLeft));
    CHECK(combinedQuickTile(QuickRight, QuickTop | QuickLeft) == QuickTop);
    CHECK(combinedQuickTile(QuickBottom, QuickTop | QuickLeft) == QuickLeft);
    CHECK(combinedQuickTile(QuickRight, QuickLeft) == QuickRight);
    CHECK(combinedQuickTile(QuickLeft, QuickLeft) == QuickLeft); // the caller goes to the next screen
    CHECK(combinedQuickTile(QuickBottom | QuickRight, QuickTop | QuickLeft) == (QuickBottom | QuickRight));

    QuickTiles tiles;
    CHECK(same(tiles.geometry(QuickLeft), {0, 0, 0.5, 1}));
    CHECK(same(tiles.geometry(QuickRight | QuickBottom), {0.5, 0.5, 1, 1}));
    CHECK(tiles.resize(QuickLeft, {0, 0, 0.7, 1})); // the other half gets the rest
    CHECK(same(tiles.geometry(QuickRight), {0.7, 0, 1, 1}));
    CHECK(!tiles.resize(QuickLeft, {0, 0.2, 0.7, 1})); // away from the top of the screen: out of its tile
    CHECK(tiles.resize(QuickRight, {0.01, 0, 1, 1}));
    CHECK(same(tiles.geometry(QuickLeft), {0, 0, QuickTiles::kSmallest, 1}));
    tiles.resetUnused({QuickRight});
    CHECK(same(tiles.geometry(QuickLeft), {0, 0, QuickTiles::kSmallest, 1}));
    tiles.resetUnused({QuickTop});
    CHECK(same(tiles.geometry(QuickLeft), {0, 0, 0.5, 1}));
}

void layouts()
{
    TileLayout layout;
    CHECK(layout.leaves().size() == 3); // as KWin starts
    CHECK(same(layout.leaves()[1]->geometry, {0.25, 0, 0.75, 1}));
    CHECK(fills(layout));
    for (const Preset preset : {Preset::TwoColumns, Preset::ThreeColumns, Preset::TwoColumnsSplit}) {
        layout.load(preset);
        CHECK(fills(layout));
    }
    CHECK(layout.leaves().size() == 3);
    CHECK(same(layout.leaves()[1]->geometry, {0, 0.5, 0.4, 1}));

    // Divide: in the direction of the row it becomes a neighbour, otherwise a column of its own
    layout.load(Preset::TwoColumns);
    const int left = layout.leaves()[0]->id;
    const int right = layout.leaves()[1]->id;
    layout.split(left, Direction::Horizontal);
    CHECK(layout.root().tiles.size() == 3);
    CHECK(same(layout.tile(left)->geometry, {0, 0, 0.25, 1}));
    layout.split(right, Direction::Vertical);
    CHECK(layout.root().tiles.size() == 3 && layout.leaves().size() == 4);
    CHECK(fills(layout));

    // The border of a column moves all tiles in it, and no tile disappears
    const int lower = layout.leaves()[3]->id;
    CHECK(layout.canMoveEdge(lower, Edge::Left) && !layout.canMoveEdge(lower, Edge::Right) && !layout.canMoveEdge(lower, Edge::Bottom));
    layout.moveEdge(lower, Edge::Left, 0.6);
    CHECK(close(layout.leaves()[2]->geometry.left, 0.6) && close(layout.leaves()[3]->geometry.left, 0.6));
    layout.moveEdge(lower, Edge::Left, 5);
    layout.moveEdge(lower, Edge::Top, -5);
    CHECK(close(layout.leaves()[3]->geometry.left, 0.85) && close(layout.leaves()[3]->geometry.top, 0.15));
    layout.moveEdge(lower, Edge::Right, 0.9); // the edge of the screen
    CHECK(fills(layout));

    // Remove: the neighbours share the space, and a column of one tile is that tile
    layout.remove(layout.leaves()[2]->id);
    CHECK(layout.leaves().size() == 3 && !layout.root().tiles[2]->isLayout());
    CHECK(fills(layout));
    layout.remove(layout.leaves()[1]->id);
    CHECK(fills(layout));
    layout.remove(layout.leaves()[1]->id);
    layout.remove(layout.leaves()[0]->id);
    CHECK(layout.leaves().empty());
    layout.remove(layout.root().id);
    CHECK(!layout.pick(5, 5, {0, 0, 10, 10}));
    layout.split(layout.root().id, Direction::Vertical);
    CHECK(layout.leaves().size() == 2 && fills(layout));
    layout.split(12345, Direction::Vertical);
    layout.remove(12345);
    layout.moveEdge(12345, Edge::Left, 0.5);
    CHECK(layout.leaves().size() == 2 && fills(layout));
}

void savedLayouts()
{
    TileLayout layout;
    layout.clear(Direction::Vertical);
    const int top = layout.add(0, 0.3, Direction::Horizontal);
    CHECK(layout.add(top, 0.9, Direction::Horizontal) > 0);
    CHECK(layout.add(top, 0.9, Direction::Horizontal) > 0); // too large: gets what is left
    CHECK(layout.add(top, 0.1, Direction::Horizontal) < 0); // nothing is left
    CHECK(layout.add(0, 0.2, Direction::Horizontal) > 0);
    CHECK(layout.add(0, -1, Direction::Horizontal) < 0);
    CHECK(layout.addFloating(0, {0, 0, 1, 1}, Direction::Horizontal) < 0); // not in a column
    layout.finish();
    CHECK(layout.leaves().size() == 3 && fills(layout));
}

void floatingTiles()
{
    TileLayout layout;
    layout.load(Preset::TwoColumns);
    const int left = layout.leaves()[0]->id;
    layout.split(left, Direction::Floating);
    CHECK(layout.leaves().size() == 2);
    const int floating = layout.leaves()[0]->id;
    CHECK(layout.tile(floating)->isFloating());
    layout.moveFloating(floating, 5, -5); // stays in its tile
    CHECK(close(layout.tile(floating)->geometry.right, 0.5) && close(layout.tile(floating)->geometry.top, 0));
    layout.moveEdge(floating, Edge::Left, -1);
    CHECK(close(layout.tile(floating)->geometry.left, 0));
    layout.split(floating, Direction::Floating);
    CHECK(layout.tile(left)->tiles.size() == 2);
    layout.remove(layout.tile(left)->tiles[1]->id);
    layout.remove(floating);
    CHECK(!layout.tile(left)->isLayout() && fills(layout));
}

void placesOfWindows()
{
    TileLayout layout;
    layout.load(Preset::TwoColumnsSplit);
    const Rect area{100, 50, 1100, 850};
    const auto leaves = layout.leaves();
    CHECK(windowGeometry(leaves[0]->geometry, area, 4) == (Rect{104, 54, 498, 448}));
    CHECK(windowGeometry(leaves[2]->geometry, area, 4) == (Rect{502, 54, 1096, 846}));
    for (const TileLayout::Tile *tile : leaves) {
        CHECK(same(relativeGeometry(windowGeometry(tile->geometry, area, 4), area, 4, tile->geometry), tile->geometry));
        CHECK(layout.pick(absoluteGeometry(tile->geometry, area).centerX(), absoluteGeometry(tile->geometry, area).centerY(), area) == tile);
    }
    CHECK(layout.pick(0, 0, area) != nullptr); // outside: the nearest one
    CHECK(layout.neighbour(leaves[0]->id, Edge::Right) == leaves[2]);
    CHECK(layout.neighbour(leaves[0]->id, Edge::Bottom) == leaves[1]);
    CHECK(layout.neighbour(leaves[0]->id, Edge::Left) == nullptr);
    CHECK(layout.neighbour(leaves[2]->id, Edge::Left) != nullptr);
}

void directions()
{
    const Rect desktop{0, 0, 300, 100};
    const std::vector<Rect> windows{{0, 0, 100, 100}, {200, 0, 300, 100}};
    const Rect middle{100, 0, 200, 100};
    CHECK(windowInDirection(windows, middle, Edge::Left, desktop) == 0);
    CHECK(windowInDirection(windows, middle, Edge::Right, desktop) == 1);
    CHECK(windowInDirection({windows[0]}, middle, Edge::Right, desktop) == 0); // around
    CHECK(windowInDirection({}, middle, Edge::Right, desktop) == -1);

    const Rect window{120, 20, 160, 60};
    CHECK(stopInDirection(windows, window, 120, Edge::Left, desktop, true) == 100);
    CHECK(stopInDirection({}, window, 120, Edge::Left, desktop, true) == 0);
    CHECK(stopInDirection(windows, window, 160, Edge::Right, desktop, true) == 200);
    CHECK(stopInDirection({{0, 70, 300, 100}}, window, 160, Edge::Right, desktop, true) == 300); // not beside it
    CHECK(stopInDirection(windows, {0, 0, 300, 50}, 300, Edge::Left, desktop, false) == 200);

    // One on the left, two above each other on the right
    const std::vector<Rect> screens{{0, 0, 100, 100}, {100, 0, 200, 50}, {100, 50, 200, 100}};
    CHECK(screenInDirection(screens, 1, Edge::Left) == 0);
    CHECK(screenInDirection(screens, 1, Edge::Bottom) == 2);
    CHECK(screenInDirection(screens, 1, Edge::Right) == 1);
    CHECK(nextScreen(screens, 0, true) == 1);
    CHECK(nextScreen(screens, 0, false) == 2);
    CHECK(nextScreen({{0, 0, 1, 1}}, 0, true) == 0);
}
} // namespace

int main()
{
    quickTiles();
    layouts();
    savedLayouts();
    floatingTiles();
    placesOfWindows();
    directions();
    return kfResult();
}
