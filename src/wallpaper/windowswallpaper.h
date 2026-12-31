/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QRectF>
#include <QTimer>
#include <QUrl>
#include <qqmlregistration.h>

#include <memory>
#include <vector>

class RegistryWatcher;

// How Windows fills the screen of a window: image, placement and color.
struct WallpaperState {
    QUrl source; // empty: only the color
    int fillMode = 2; // QQuickImage::FillMode
    bool actualSize = false; // one image pixel per screen pixel (center, tile)
    QRectF clip; // part of the image on this screen when it spans all of them
    QColor color = Qt::black;

    bool operator==(const WallpaperState &other) const = default;
};

class WindowsWallpaper : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuickWindow *window READ window WRITE setWindow NOTIFY windowChanged)
    Q_PROPERTY(QUrl source READ source NOTIFY changed)
    Q_PROPERTY(int fillMode READ fillMode NOTIFY changed)
    Q_PROPERTY(bool actualSize READ actualSize NOTIFY changed)
    Q_PROPERTY(bool clipped READ clipped NOTIFY changed)
    Q_PROPERTY(QRectF clip READ clip NOTIFY changed)
    Q_PROPERTY(QColor color READ color NOTIFY changed)
    Q_PROPERTY(bool known READ known NOTIFY knownChanged)

public:
    explicit WindowsWallpaper(QObject *parent = nullptr);
    ~WindowsWallpaper() override;

    QQuickWindow *window() const
    {
        return m_window;
    }
    void setWindow(QQuickWindow *window);

    QUrl source() const
    {
        return m_state.source;
    }
    int fillMode() const
    {
        return m_state.fillMode;
    }
    bool actualSize() const
    {
        return m_state.actualSize;
    }
    bool clipped() const
    {
        return !m_state.clip.isEmpty();
    }
    QRectF clip() const
    {
        return m_state.clip;
    }
    QColor color() const
    {
        return m_state.color;
    }
    // Windows has answered at least once
    bool known() const
    {
        return m_known;
    }

Q_SIGNALS:
    void windowChanged();
    void changed();
    void knownChanged();

private:
    void refresh();
    void setState(const WallpaperState &state);

    QPointer<QQuickWindow> m_window;
    WallpaperState m_state;
    QTimer m_refreshTimer;
    bool m_known = false;
    bool m_reading = false;
    bool m_readAgain = false;
    std::vector<std::unique_ptr<RegistryWatcher>> m_watchers;
};
