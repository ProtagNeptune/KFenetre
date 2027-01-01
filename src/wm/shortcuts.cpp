// SPDX-License-Identifier: GPL-2.0-or-later
// Names, texts and default keys: KWin, src/useractions.cpp and src/plugins/tileseditor/tileseditoreffect.cpp
#include "shortcuts.h"

#include <KGlobalAccel>
#include <KLocalizedString>

namespace kfenetre::wm
{

template<typename Slot>
void Shortcuts::add(const char *name, const QString &text, const QKeySequence &keys, bool repeats, Slot slot)
{
    auto *const action = new QAction(text, this);
    action->setObjectName(QLatin1String(name));
    action->setAutoRepeat(repeats);
    action->setProperty("componentName", QStringLiteral("kwin"));
    action->setProperty("componentDisplayName", QStringLiteral("KWin"));
    connect(action, &QAction::triggered, this, slot);
    KGlobalAccel::setGlobalShortcut(action, QList<QKeySequence>{keys});
}

Shortcuts::Shortcuts(WindowManager &manager, TileEditor &editor)
{
    WindowManager *const wm = &manager;
    TileEditor *const tiles = &editor;
    const auto quick = [wm](unsigned tile) {
        return [wm, tile] {
            wm->quickTile(tile);
        };
    };
    const auto custom = [wm](Edge edge) {
        return [wm, edge] {
            wm->customTile(edge);
        };
    };
    const auto to = [wm](void (WindowManager::*function)(Edge), Edge edge) {
        return [wm, function, edge] {
            (wm->*function)(edge);
        };
    };
    const QKeySequence none;

    add("Window Quick Tile Left", i18nd("kfenetre", "Quick Tile Window to the Left"), Qt::META | Qt::Key_Left, true, quick(QuickLeft));
    add("Window Quick Tile Right", i18nd("kfenetre", "Quick Tile Window to the Right"), Qt::META | Qt::Key_Right, true, quick(QuickRight));
    add("Window Quick Tile Top", i18nd("kfenetre", "Quick Tile Window to the Top"), Qt::META | Qt::Key_Up, true, quick(QuickTop));
    add("Window Quick Tile Bottom", i18nd("kfenetre", "Quick Tile Window to the Bottom"), Qt::META | Qt::Key_Down, true, quick(QuickBottom));
    add("Window Quick Tile Top Left", i18nd("kfenetre", "Quick Tile Window to the Top Left"), none, true, quick(QuickTop | QuickLeft));
    add("Window Quick Tile Bottom Left", i18nd("kfenetre", "Quick Tile Window to the Bottom Left"), none, true, quick(QuickBottom | QuickLeft));
    add("Window Quick Tile Top Right", i18nd("kfenetre", "Quick Tile Window to the Top Right"), none, true, quick(QuickTop | QuickRight));
    add("Window Quick Tile Bottom Right", i18nd("kfenetre", "Quick Tile Window to the Bottom Right"), none, true, quick(QuickBottom | QuickRight));
    add("Window Custom Quick Tile Left", i18nd("kfenetre", "Custom Quick Tile Window to the Left"), none, true, custom(Edge::Left));
    add("Window Custom Quick Tile Right", i18nd("kfenetre", "Custom Quick Tile Window to the Right"), none, true, custom(Edge::Right));
    add("Window Custom Quick Tile Top", i18nd("kfenetre", "Custom Quick Tile Window to the Top"), none, true, custom(Edge::Top));
    add("Window Custom Quick Tile Bottom", i18nd("kfenetre", "Custom Quick Tile Window to the Bottom"), none, true, custom(Edge::Bottom));
    add("Edit Tiles", i18nd("kfenetre", "Toggle Tiles Editor"), Qt::META | Qt::Key_T, false, [tiles] {
        tiles->toggle();
    });

    add("Window Close", i18nd("kfenetre", "Close Window"), Qt::ALT | Qt::Key_F4, true, [wm] {
        wm->close();
    });
    add("Window Maximize", i18nd("kfenetre", "Maximize Window"), Qt::META | Qt::Key_PageUp, false, [wm] {
        wm->maximize();
    });
    add("Window Minimize", i18nd("kfenetre", "Minimize Window"), Qt::META | Qt::Key_PageDown, false, [wm] {
        wm->minimize();
    });
    add("Window Restore", i18nd("kfenetre", "Restore Window"), Qt::META | Qt::Key_Backspace, true, [wm] {
        wm->restore();
    });
    add("Window Above Other Windows", i18nd("kfenetre", "Keep Window Above Others"), none, true, [wm] {
        wm->keepAbove();
    });
    add("Window Move Center", i18nd("kfenetre", "Move Window to the Center"), none, true, [wm] {
        wm->center();
    });
    add("Window Pack Left", i18nd("kfenetre", "Move Window Left"), none, true, to(&WindowManager::pack, Edge::Left));
    add("Window Pack Right", i18nd("kfenetre", "Move Window Right"), none, true, to(&WindowManager::pack, Edge::Right));
    add("Window Pack Up", i18nd("kfenetre", "Move Window Up"), none, true, to(&WindowManager::pack, Edge::Top));
    add("Window Pack Down", i18nd("kfenetre", "Move Window Down"), none, true, to(&WindowManager::pack, Edge::Bottom));
    add("Window Grow Horizontal", i18nd("kfenetre", "Expand Window Horizontally"), none, true, [wm] {
        wm->grow(Qt::Horizontal);
    });
    add("Window Shrink Horizontal", i18nd("kfenetre", "Shrink Window Horizontally"), none, true, [wm] {
        wm->shrink(Qt::Horizontal);
    });
    add("Window Grow Vertical", i18nd("kfenetre", "Expand Window Vertically"), none, true, [wm] {
        wm->grow(Qt::Vertical);
    });
    add("Window Shrink Vertical", i18nd("kfenetre", "Shrink Window Vertically"), none, true, [wm] {
        wm->shrink(Qt::Vertical);
    });

    add("Switch Window Left", i18nd("kfenetre", "Switch to Window to the Left"), Qt::META | Qt::ALT | Qt::Key_Left, true, to(&WindowManager::switchWindow, Edge::Left));
    add("Switch Window Right", i18nd("kfenetre", "Switch to Window to the Right"), Qt::META | Qt::ALT | Qt::Key_Right, true, to(&WindowManager::switchWindow, Edge::Right));
    add("Switch Window Up", i18nd("kfenetre", "Switch to Window Above"), Qt::META | Qt::ALT | Qt::Key_Up, true, to(&WindowManager::switchWindow, Edge::Top));
    add("Switch Window Down", i18nd("kfenetre", "Switch to Window Below"), Qt::META | Qt::ALT | Qt::Key_Down, true, to(&WindowManager::switchWindow, Edge::Bottom));

    add("Window to Next Screen", i18nd("kfenetre", "Move Window to Next Screen"), Qt::META | Qt::SHIFT | Qt::Key_Right, true, [wm] {
        wm->toNextScreen(true);
    });
    add("Window to Previous Screen", i18nd("kfenetre", "Move Window to Previous Screen"), Qt::META | Qt::SHIFT | Qt::Key_Left, true, [wm] {
        wm->toNextScreen(false);
    });
    add("Window One Screen to the Right", i18nd("kfenetre", "Move Window One Screen to the Right"), none, true, to(&WindowManager::toScreen, Edge::Right));
    add("Window One Screen to the Left", i18nd("kfenetre", "Move Window One Screen to the Left"), none, true, to(&WindowManager::toScreen, Edge::Left));
    add("Window One Screen Up", i18nd("kfenetre", "Move Window One Screen Up"), none, true, to(&WindowManager::toScreen, Edge::Top));
    add("Window One Screen Down", i18nd("kfenetre", "Move Window One Screen Down"), none, true, to(&WindowManager::toScreen, Edge::Bottom));
}

} // namespace kfenetre::wm
