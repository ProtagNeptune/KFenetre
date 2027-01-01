// SPDX-License-Identifier: GPL-2.0-or-later
// Made after the tile editor of KWin: src/plugins/tileseditor
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#include "tileeditor.h"

#include <KLocalizedString>

#include <QApplication>
#include <QBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QStyleFactory>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kfenetre::wm
{

namespace
{
using Direction = TileLayout::Direction;

constexpr double kHandle = 7; ///< half the width of the area in which a border can be taken

/// The same look over every wallpaper, whatever the theme is
QPalette darkPalette(const QColor &accent)
{
    QPalette palette(QColor(60, 64, 70), QColor(35, 38, 42));
    palette.setColor(QPalette::WindowText, Qt::white);
    palette.setColor(QPalette::Text, Qt::white);
    palette.setColor(QPalette::ButtonText, Qt::white);
    palette.setColor(QPalette::Base, QColor(27, 30, 33));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::Accent, accent);
    return palette;
}

/// Small pictures of tiles, drawn here so that they always have the color of the text
template<typename Draw>
QIcon drawnIcon(const QSize &size, qreal scale, Draw draw)
{
    QPixmap pixmap(size * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setPen(QPen(Qt::white, 1));
    draw(painter, QRectF(QPointF(0, 0), QSizeF(size)).adjusted(1.5, 1.5, -1.5, -1.5));
    painter.end();
    return QIcon(pixmap);
}

QIcon layoutIcon(TileLayout::Preset preset, qreal scale)
{
    return drawnIcon({30, 18}, scale, [preset](QPainter &painter, const QRectF &r) {
        TileLayout layout;
        layout.load(preset);
        for (const TileLayout::Tile *tile : layout.leaves()) {
            const Rect &g = tile->geometry;
            painter.drawRect(QRectF(r.left() + g.left * r.width(), r.top() + g.top * r.height(), g.width() * r.width(), g.height() * r.height()));
        }
    });
}
} // namespace

EditorWindow::EditorWindow(WindowManager &manager, const Screen &screen)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowStaysOnTopHint)
    , m_manager(manager)
    , m_screen(screen)
    , m_tiles(manager.tiles(screen.id))
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setWindowTitle(i18nd("kfenetre", "Toggle Tiles Editor"));
    // Buttons of the Windows style are hard to see on a transparent window
    if (QStyle *const fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
        fusion->setParent(this);
        setStyle(fusion);
    }
    setPalette(darkPalette(palette().color(QPalette::Accent)));
}

void EditorWindow::open(bool active)
{
    const HWND own = reinterpret_cast<HWND>(winId());
    const Rect &r = m_screen.free;
    const auto place = [&] {
        SetWindowPos(own, HWND_TOPMOST, int(r.left), int(r.top), int(r.width()), int(r.height()), SWP_NOACTIVATE);
    };
    place(); // twice: see Outline::show()
    makeToolbar();
    show();
    place();
    sync();
    if (active) {
        activate(own);
        setFocus();
    }
}

Rect EditorWindow::area() const
{
    return {0, 0, double(width()), double(height())};
}

QRectF EditorWindow::frame(const TileLayout::Tile &tile) const
{
    const Rect r = absoluteGeometry(tile.geometry, area());
    return QRectF(r.left, r.top, r.width(), r.height()).adjusted(4, 4, -4, -4);
}

void EditorWindow::makeToolbar()
{
    m_toolbar = new QWidget(this);
    m_toolbar->setAutoFillBackground(true);
    auto *const row = new QHBoxLayout(m_toolbar);
    row->addWidget(new QLabel(i18nd("kfenetre", "Padding:"), m_toolbar));
    auto *const padding = new QSpinBox(m_toolbar);
    padding->setRange(0, 36);
    padding->setValue(m_tiles.padding);
    connect(padding, &QSpinBox::valueChanged, this, [this](int value) {
        m_tiles.padding = value;
        changed();
    });
    row->addWidget(padding);
    row->addSpacing(8);
    row->addWidget(new QLabel(i18nd("kfenetre", "Load Layout…"), m_toolbar));
    for (const TileLayout::Preset preset : {TileLayout::Preset::TwoColumns, TileLayout::Preset::ThreeColumns, TileLayout::Preset::TwoColumnsSplit}) {
        auto *const button = new QPushButton(m_toolbar);
        button->setIconSize({30, 18});
        button->setIcon(layoutIcon(preset, devicePixelRatioF()));
        connect(button, &QPushButton::clicked, this, [this, preset] {
            m_tiles.layout.load(preset);
            changed();
        });
        row->addWidget(button);
    }
    row->addSpacing(8);
    auto *const close = new QPushButton(i18nd("kfenetre", "Close"), m_toolbar);
    connect(close, &QPushButton::clicked, this, &EditorWindow::closed, Qt::QueuedConnection);
    row->addWidget(close);
}

EditorWindow::Panel EditorWindow::makePanel(const TileLayout::Tile &tile)
{
    Panel panel;
    panel.widget = new QWidget(this);
    panel.buttons = new QBoxLayout(QBoxLayout::TopToBottom, panel.widget);
    panel.buttons->setContentsMargins(0, 0, 0, 0);
    const int id = tile.id;
    const qreal scale = devicePixelRatioF();
    const auto add = [&](const QString &text, const QIcon &icon, auto action) {
        auto *const button = new QPushButton(icon, text, panel.widget);
        button->setToolTip(text);
        button->setObjectName(text); // the text comes back when the tile is wide enough
        // Later: the change removes this button
        connect(button, &QPushButton::clicked, this, [this, action] {
            action();
            changed();
        }, Qt::QueuedConnection);
        panel.buttons->addWidget(button);
    };
    add(i18nd("kfenetre", "Split Left/Right"), drawnIcon({16, 16}, scale, [](QPainter &p, const QRectF &r) {
            p.drawRect(r);
            p.drawLine(QPointF(r.center().x(), r.top()), QPointF(r.center().x(), r.bottom()));
        }), [this, id] {
            m_tiles.layout.split(id, Direction::Horizontal);
        });
    add(i18nd("kfenetre", "Split Top/Bottom"), drawnIcon({16, 16}, scale, [](QPainter &p, const QRectF &r) {
            p.drawRect(r);
            p.drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
        }), [this, id] {
            m_tiles.layout.split(id, Direction::Vertical);
        });
    add(i18nd("kfenetre", "Add Floating Tile"), drawnIcon({16, 16}, scale, [](QPainter &p, const QRectF &r) {
            p.drawRect(r.adjusted(0, 0, -4, -4));
            p.drawRect(r.adjusted(4, 4, 0, 0));
        }), [this, id] {
            m_tiles.layout.split(id, Direction::Floating);
        });
    if (tile.parent) {
        add(i18nd("kfenetre", "Delete"), drawnIcon({16, 16}, scale, [](QPainter &p, const QRectF &r) {
                const QRectF cross = r.adjusted(2, 2, -2, -2);
                p.setRenderHint(QPainter::Antialiasing);
                p.drawLine(cross.topLeft(), cross.bottomRight());
                p.drawLine(cross.topRight(), cross.bottomLeft());
            }), [this, id] {
                m_tiles.layout.remove(id);
            });
    }
    return panel;
}

void EditorWindow::sync()
{
    if (!m_toolbar) {
        return;
    }
    std::vector<const TileLayout::Tile *> leaves = m_tiles.layout.leaves();
    if (leaves.empty()) {
        leaves.push_back(&m_tiles.layout.root());
    }
    for (auto it = m_panels.begin(); it != m_panels.end();) {
        const bool there = std::any_of(leaves.begin(), leaves.end(), [&it](const TileLayout::Tile *tile) {
            return tile->id == it.key();
        });
        if (there) {
            ++it;
        } else {
            it->widget->hide();
            it->widget->deleteLater();
            it = m_panels.erase(it);
        }
    }
    for (const TileLayout::Tile *tile : leaves) {
        auto it = m_panels.find(tile->id);
        if (it == m_panels.end()) {
            it = m_panels.insert(tile->id, makePanel(*tile));
        }
        const QRectF space = frame(*tile).adjusted(8, 8, -8, -8);
        // Text under each other, and only pictures side by side if there is no room for that
        const auto arrangeButtons = [&](bool compact) {
            it->buttons->setDirection(compact ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
            const QList<QPushButton *> buttons = it->widget->findChildren<QPushButton *>();
            for (QPushButton *button : buttons) {
                button->setText(compact ? QString() : button->objectName());
            }
            it->buttons->invalidate();
            return it->buttons->sizeHint();
        };
        QSize size = arrangeButtons(false);
        if (size.width() > space.width() || size.height() > space.height()) {
            size = arrangeButtons(true);
        }
        it->widget->resize(size);
        it->widget->move(QPoint(qRound(space.center().x() - size.width() / 2.0), qRound(space.center().y() - size.height() / 2.0)));
        it->widget->show();
        if (tile->isFloating()) {
            it->widget->raise();
        }
    }
    m_toolbar->adjustSize();
    m_toolbar->move(width() - m_toolbar->width(), 0);
    m_toolbar->raise();
    m_toolbar->show();
    update();
}

void EditorWindow::changed()
{
    sync();
    m_manager.arrange(m_screen.id);
    m_manager.saveTiles(m_screen.id);
}

void EditorWindow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), QColor(20, 22, 26, 150));
    std::vector<const TileLayout::Tile *> leaves = m_tiles.layout.leaves();
    if (leaves.empty()) {
        leaves.push_back(&m_tiles.layout.root());
    }
    for (const TileLayout::Tile *tile : leaves) { // the floating ones come last, on top of the others
        painter.setPen(QPen(Qt::white, 1));
        painter.setBrush(tile->isFloating() ? QColor(50, 54, 60, 200) : QColor(255, 255, 255, 14));
        painter.drawRoundedRect(frame(*tile), 5, 5);
    }
    if (const TileLayout::Tile *const tile = m_held.tile >= 0 && !m_held.whole ? m_tiles.layout.tile(m_held.tile) : nullptr) {
        const Rect r = absoluteGeometry(tile->geometry, area());
        QColor color = palette().color(QPalette::Accent);
        color.setAlphaF(0.7f);
        const bool sideways = m_held.edge == Edge::Left || m_held.edge == Edge::Right;
        const double at = m_held.edge == Edge::Left ? r.left : m_held.edge == Edge::Top ? r.top : m_held.edge == Edge::Right ? r.right : r.bottom;
        painter.fillRect(sideways ? QRectF(at - 2, r.top, 4, r.height()) : QRectF(r.left, at - 2, r.width(), 4), color);
    }
}

void EditorWindow::resizeEvent(QResizeEvent *)
{
    sync();
}

void EditorWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        QMetaObject::invokeMethod(this, &EditorWindow::closed, Qt::QueuedConnection);
        return;
    }
    QWidget::keyPressEvent(event);
}

EditorWindow::Handle EditorWindow::handleAt(const QPointF &position) const
{
    const auto edgeAt = [&](const TileLayout::Tile &tile, double reach) {
        Handle handle;
        const Rect r = absoluteGeometry(tile.geometry, area());
        const double x = position.x();
        const double y = position.y();
        if (x < r.left - reach || x > r.right + reach || y < r.top - reach || y > r.bottom + reach) {
            return handle;
        }
        double nearest = kHandle;
        const std::pair<Edge, double> sides[] = {{Edge::Left, std::abs(x - r.left)}, {Edge::Top, std::abs(y - r.top)}, {Edge::Right, std::abs(x - r.right)}, {Edge::Bottom, std::abs(y - r.bottom)}};
        for (const auto &[edge, distance] : sides) {
            if (distance <= nearest && m_tiles.layout.canMoveEdge(tile.id, edge)) {
                handle.tile = tile.id;
                handle.edge = edge;
                nearest = distance;
            }
        }
        return handle;
    };
    const std::vector<const TileLayout::Tile *> leaves = m_tiles.layout.leaves();
    for (auto it = leaves.rbegin(); it != leaves.rend(); ++it) {
        if (!(*it)->isFloating()) {
            continue;
        }
        Handle handle = edgeAt(**it, kHandle);
        if (handle.tile < 0 && absoluteGeometry((*it)->geometry, area()).contains(position.x(), position.y())) {
            handle.tile = (*it)->id;
            handle.whole = true;
        }
        if (handle.tile >= 0) {
            return handle;
        }
    }
    for (const TileLayout::Tile *tile : leaves) {
        const Handle handle = tile->isFloating() ? Handle{} : edgeAt(*tile, 0);
        if (handle.tile >= 0) {
            return handle;
        }
    }
    return {};
}

void EditorWindow::setPointer(const Handle &handle)
{
    if (handle.tile < 0) {
        unsetCursor();
    } else if (handle.whole) {
        setCursor(Qt::SizeAllCursor);
    } else {
        setCursor(handle.edge == Edge::Left || handle.edge == Edge::Right ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    }
}

void EditorWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_held = handleAt(event->position());
        m_pressed = true;
        m_last = event->position();
        update();
    }
}

void EditorWindow::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF position = event->position();
    if (!m_pressed) {
        const Handle before = std::exchange(m_held, handleAt(position));
        setPointer(m_held);
        if (before.tile != m_held.tile || before.edge != m_held.edge || before.whole != m_held.whole) {
            update();
        }
        return;
    }
    const TileLayout::Tile *const tile = m_held.tile >= 0 ? m_tiles.layout.tile(m_held.tile) : nullptr;
    if (!tile || width() < 1 || height() < 1) {
        return;
    }
    if (m_held.whole) {
        m_tiles.layout.moveFloating(m_held.tile, tile->geometry.left + (position.x() - m_last.x()) / width(), tile->geometry.top + (position.y() - m_last.y()) / height());
    } else {
        const bool sideways = m_held.edge == Edge::Left || m_held.edge == Edge::Right;
        m_tiles.layout.moveEdge(m_held.tile, m_held.edge, sideways ? position.x() / width() : position.y() / height());
    }
    m_last = position;
    sync();
}

void EditorWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !m_pressed) {
        return;
    }
    m_pressed = false;
    if (m_held.tile >= 0) {
        changed();
    } else {
        QMetaObject::invokeMethod(this, &EditorWindow::closed, Qt::QueuedConnection); // a click beside the buttons, as in KWin
    }
}

TileEditor::TileEditor(WindowManager &manager)
    : m_manager(manager)
{
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            QMetaObject::invokeMethod(this, &TileEditor::close, Qt::QueuedConnection); // another window came to the front
        }
    });
}

void TileEditor::toggle()
{
    if (!m_windows.empty()) {
        close();
        return;
    }
    const std::vector<Screen> all = screens();
    POINT p{};
    GetCursorPos(&p);
    const int active = screenAt(all, p.x, p.y);
    for (std::size_t i = 0; i < all.size(); ++i) {
        m_windows.push_back(std::make_unique<EditorWindow>(m_manager, all[i]));
        connect(m_windows.back().get(), &EditorWindow::closed, this, &TileEditor::close);
    }
    for (std::size_t i = 0; i < m_windows.size(); ++i) {
        if (int(i) != active) {
            m_windows[i]->open(false);
        }
    }
    if (active >= 0) {
        m_windows[std::size_t(active)]->open(true); // last, so that it keeps the keyboard
    }
}

void TileEditor::close()
{
    for (std::unique_ptr<EditorWindow> &window : m_windows) {
        window->hide();
        window.release()->deleteLater(); // it may have sent the signal
    }
    m_windows.clear();
}

} // namespace kfenetre::wm
