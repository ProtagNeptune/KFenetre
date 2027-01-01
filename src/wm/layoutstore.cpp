// SPDX-License-Identifier: GPL-2.0-or-later
// The format is the one of KWin: src/tiles/tilemanager.cpp
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#include "layoutstore.h"

#include <KConfig>
#include <KConfigGroup>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace kfenetre::wm
{

namespace
{
using Direction = TileLayout::Direction;

KConfigGroup group(KConfig &config, const std::wstring &screen)
{
    return config.group(QStringLiteral("Tiling")).group(QString::fromStdWString(screen));
}

Direction directionOf(const QJsonObject &object)
{
    const QString name = object.value(QLatin1String("layoutDirection")).toString();
    return name == QLatin1String("horizontal") ? Direction::Horizontal : name == QLatin1String("vertical") ? Direction::Vertical : Direction::Floating;
}

void read(const QJsonObject &object, TileLayout &layout, int parent, int depth)
{
    constexpr int deepest = 16; // a damaged file
    const QJsonArray tiles = object.value(QLatin1String("tiles")).toArray();
    const Direction along = layout.tile(parent)->direction;
    for (const QJsonValue &value : tiles) {
        const QJsonObject tile = value.toObject();
        const bool divided = depth < deepest && !tile.value(QLatin1String("tiles")).toArray().isEmpty();
        const Direction own = divided ? directionOf(tile) : Direction::Horizontal;
        const double width = tile.value(QLatin1String("width")).toDouble();
        const double height = tile.value(QLatin1String("height")).toDouble();
        int id = -1;
        if (along == Direction::Floating) {
            const double x = tile.value(QLatin1String("x")).toDouble();
            const double y = tile.value(QLatin1String("y")).toDouble();
            id = layout.addFloating(parent, {x, y, x + width, y + height}, own);
        } else {
            id = layout.add(parent, along == Direction::Horizontal ? width : height, own);
        }
        if (id >= 0 && divided) {
            read(tile, layout, id, depth + 1);
        }
    }
}

QJsonObject write(const TileLayout::Tile &tile)
{
    QJsonObject object;
    const Rect &g = tile.geometry;
    if (tile.parent) {
        if (tile.parent->direction != Direction::Vertical) {
            object.insert(QLatin1String("width"), g.width());
        }
        if (tile.parent->direction != Direction::Horizontal) {
            object.insert(QLatin1String("height"), g.height());
        }
        if (tile.parent->direction == Direction::Floating) {
            object.insert(QLatin1String("x"), g.left);
            object.insert(QLatin1String("y"), g.top);
        }
    }
    if (tile.isLayout() || !tile.parent) {
        object.insert(QLatin1String("layoutDirection"),
                      tile.direction == Direction::Horizontal     ? QStringLiteral("horizontal")
                          : tile.direction == Direction::Vertical ? QStringLiteral("vertical")
                                                                  : QStringLiteral("floating"));
        QJsonArray tiles;
        for (const auto &child : tile.tiles) {
            tiles.append(write(*child));
        }
        object.insert(QLatin1String("tiles"), tiles);
    }
    return object;
}
} // namespace

void loadLayout(const std::wstring &screen, TileLayout &layout, int &padding)
{
    KConfig config(QStringLiteral("kfenetrerc"), KConfig::SimpleConfig);
    const KConfigGroup saved = group(config, screen);
    padding = std::clamp(saved.readEntry("padding", padding), 0, 100);
    const QJsonDocument document = QJsonDocument::fromJson(saved.readEntry("tiles", QByteArray()));
    if (!document.isObject()) {
        return;
    }
    const QJsonObject root = document.object();
    layout.clear(root.value(QLatin1String("tiles")).toArray().isEmpty() ? Direction::Horizontal : directionOf(root));
    read(root, layout, layout.root().id, 0);
    layout.finish();
}

void saveLayout(const std::wstring &screen, const TileLayout &layout, int padding)
{
    KConfig config(QStringLiteral("kfenetrerc"), KConfig::SimpleConfig);
    KConfigGroup saved = group(config, screen);
    saved.writeEntry("tiles", QJsonDocument(write(layout.root())).toJson(QJsonDocument::Compact));
    saved.writeEntry("padding", padding);
    config.syncNow();
}

} // namespace kfenetre::wm
