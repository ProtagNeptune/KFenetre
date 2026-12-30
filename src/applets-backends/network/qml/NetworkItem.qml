/*
    SPDX-FileCopyrightText: 2013-2017 Jan Grulich <jgrulich@redhat.com>
    SPDX-FileCopyrightText: 2020 Nate Graham <nate@kde.org>
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/
// One connection, in the style of ConnectionItem.qml of plasma-nm.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3

PC3.ItemDelegate {
    id: item

    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property string actionText: ""
    property string actionIcon: ""

    signal actionTriggered()

    hoverEnabled: true
    text: title
    Accessible.description: subtitle

    onClicked: actionTriggered()

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing * 2

        Kirigami.Icon {
            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            source: item.iconName
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            PC3.Label {
                Layout.fillWidth: true
                text: item.title
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            PC3.Label {
                Layout.fillWidth: true
                visible: text !== ""
                text: item.subtitle
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font: Kirigami.Theme.smallFont
                opacity: 0.75
            }
        }

        PC3.ToolButton {
            visible: item.actionText !== ""
            icon.name: item.actionIcon
            text: item.actionText
            onClicked: item.actionTriggered()
        }
    }
}
