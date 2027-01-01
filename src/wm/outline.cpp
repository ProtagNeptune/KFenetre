// SPDX-License-Identifier: GPL-2.0-or-later
#include "outline.h"

#include <QPainter>

namespace kfenetre::wm
{

Outline::Outline()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
}

void Outline::show(const Rect &rect, HWND window)
{
    if (isVisible() && rect == m_rect) {
        return;
    }
    m_rect = rect;
    const HWND own = reinterpret_cast<HWND>(winId());
    const auto place = [&] {
        SetWindowPos(own, window, int(rect.left), int(rect.top), int(rect.width()), int(rect.height()), SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    };
    place(); // before it is seen, and again because Qt moves it when it appears or gets to a screen with another scale
    QWidget::show();
    place();
}

void Outline::hide()
{
    if (isVisible()) {
        QWidget::hide();
    }
}

void Outline::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor color = palette().color(QPalette::Accent);
    painter.setPen(QPen(color, 2));
    color.setAlphaF(0.3f);
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 7, 7);
}

} // namespace kfenetre::wm
