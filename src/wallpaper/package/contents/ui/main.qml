/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import org.kde.plasma.plasmoid
import org.kfenetre.wallpaper as Windows

WallpaperItem {
    id: root

    // The desktop stays hidden meanwhile (patch 0083). Not "loading": the panels would wait for a slow drive too.
    readonly property bool pictureLoading: !wallpaper.known || image.status === Image.Loading

    Windows.WindowsWallpaper {
        id: wallpaper
        window: root.Window.window
    }

    Rectangle {
        anchors.fill: parent
        color: wallpaper.color
    }

    Image {
        id: image

        // Right-to-left languages mirror Plasma, but Windows starts its tiles at the left in every language
        LayoutMirroring.enabled: false

        readonly property real pixelRatio: Screen.devicePixelRatio

        // Centered and tiled images keep their size in screen pixels
        width: wallpaper.actualSize ? root.width * pixelRatio : root.width
        height: wallpaper.actualSize ? root.height * pixelRatio : root.height
        scale: wallpaper.actualSize ? 1 / pixelRatio : 1
        transformOrigin: Item.TopLeft
        horizontalAlignment: fillMode === Image.Tile ? Image.AlignLeft : Image.AlignHCenter
        verticalAlignment: fillMode === Image.Tile ? Image.AlignTop : Image.AlignVCenter

        source: wallpaper.source
        fillMode: wallpaper.fillMode
        sourceClipRect: wallpaper.clipped ? wallpaper.clip : undefined
        sourceSize: wallpaper.actualSize || wallpaper.clipped
            ? undefined
            : Qt.size(Math.round(root.width * pixelRatio), Math.round(root.height * pixelRatio))

        asynchronous: true
        autoTransform: true
        cache: false
        retainWhileLoading: true
        smooth: true
    }
}
