/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    twinFormLayouts: parentLayout

    property alias formLayout: root

    QQC2.Label {
        Layout.maximumWidth: Kirigami.Units.gridUnit * 20
        text: i18nd("kfenetre", "Every screen shows the wallpaper chosen in Windows, and follows it when it changes.")
        wrapMode: Text.WordWrap
    }

    QQC2.Button {
        icon.name: "configure"
        text: i18nd("kfenetre", "Open the Windows Settings…")
        onClicked: Qt.openUrlExternally("ms-settings:personalization-background")
    }
}
