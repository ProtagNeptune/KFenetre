/*
    SPDX-FileCopyrightText: 2013-2014 Jan Grulich <jgrulich@redhat.com>
    SPDX-FileCopyrightText: 2014-2015 David Rosca <nowrep@gmail.com>
    SPDX-FileCopyrightText: 2020 Nate Graham <nate@kde.org>
    SPDX-FileCopyrightText: 2024 ivan tkachenko <me@ratijas.tk>
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/
// The Bluetooth widget of bluedevil, reduced to what Windows offers. Windows has no public function to connect, pair or
// remove a device, so those open its settings page. Texts that bluedevil also has use its translation domain.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

import plasma.applet.org.kfenetre.bluetooth

PlasmoidItem {
    id: main

    readonly property string domain: "plasma_applet_org.kde.plasma.bluetooth"

    BluetoothControl {
        id: bluetooth
        detailed: main.expanded
    }

    function openSettings(): void {
        Qt.openUrlExternally("ms-settings:bluetooth");
    }

    function typeLabel(type: string): string {
        switch (type) {
        case "headset":
            return i18nd(domain, "Headset");
        case "headphones":
            return i18n("Headphones");
        case "audio":
            return i18nd(domain, "Audio device");
        case "keyboard":
            return i18nd(domain, "Keyboard");
        case "mouse":
            return i18nd(domain, "Mouse");
        case "joypad":
            return i18nd(domain, "Joypad");
        case "tablet":
            return i18nd(domain, "Drawing tablet");
        case "phone":
            return i18nd(domain, "Phone");
        case "computer":
            return i18n("Computer");
        case "network":
            return i18nd(domain, "Network");
        case "camera":
            return i18nd(domain, "Camera");
        case "printer":
            return i18nd(domain, "Printer");
        }
        return "";
    }

    switchWidth: Kirigami.Units.gridUnit * 10
    switchHeight: Kirigami.Units.gridUnit * 10

    Plasmoid.title: i18nd(domain, "Bluetooth")
    Plasmoid.status: bluetooth.enabled ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus
    Plasmoid.icon: {
        if (!bluetooth.enabled) {
            return "network-bluetooth-inactive-symbolic";
        }
        return bluetooth.connectedNames.length > 0 ? "network-bluetooth-activated-symbolic" : "network-bluetooth-symbolic";
    }

    toolTipMainText: Plasmoid.title
    toolTipSubText: {
        if (!bluetooth.available) {
            return i18nd(domain, "No adapters available");
        }
        if (!bluetooth.enabled) {
            return i18nd(domain, "Bluetooth is disabled; middle-click to enable");
        }
        const lines = bluetooth.connectedNames.length > 0
            ? Array.from(bluetooth.connectedNames)
            : [i18nd(domain, "No connected devices")];
        lines.push(i18nd(domain, "Middle-click to disable Bluetooth"));
        return lines.join("\n");
    }
    toolTipTextFormat: Text.PlainText

    compactRepresentation: MouseArea {
        property bool wasExpanded: false

        Layout.minimumWidth: height
        Layout.minimumHeight: width

        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        Accessible.name: Plasmoid.title
        Accessible.role: Accessible.Button

        onPressed: wasExpanded = main.expanded
        onClicked: mouse => {
            if (mouse.button === Qt.MiddleButton) {
                bluetooth.setEnabled(!bluetooth.enabled);
            } else {
                main.expanded = !wasExpanded;
            }
        }

        Kirigami.Icon {
            anchors.fill: parent
            source: Plasmoid.icon
            active: parent.containsMouse
        }
    }

    fullRepresentation: PlasmaExtras.Representation {
        Layout.minimumWidth: Kirigami.Units.gridUnit * 18
        Layout.minimumHeight: Kirigami.Units.gridUnit * 14
        Layout.preferredWidth: Kirigami.Units.gridUnit * 20
        Layout.preferredHeight: Kirigami.Units.gridUnit * 18

        collapseMarginsHint: true

        header: PlasmaExtras.PlasmoidHeading {
            visible: bluetooth.available

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                PC3.Switch {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                    text: i18ndc(main.domain, "@option:check", "Enable Bluetooth")
                    enabled: bluetooth.switchable
                    checked: bluetooth.enabled
                    onToggled: {
                        bluetooth.setEnabled(checked);
                        checked = Qt.binding(() => bluetooth.enabled);
                    }
                }

                PC3.ToolButton {
                    visible: bluetooth.enabled
                    icon.name: "list-add-symbolic"
                    text: i18ndc(main.domain, "@action:button", "Pair Device…")
                    onClicked: main.openSettings()
                }
            }
        }

        contentItem: Item {
            PC3.ScrollView {
                anchors.fill: parent
                visible: bluetooth.enabled && list.count > 0

                PC3.ScrollBar.horizontal.policy: PC3.ScrollBar.AlwaysOff

                contentItem: ListView {
                    id: list
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: bluetooth.devices

                    delegate: PC3.ItemDelegate {
                        id: device

                        required property var model
                        readonly property string details: {
                            const parts = [main.typeLabel(model.deviceType), model.connected ? i18n("Connected") : ""];
                            return parts.filter(part => part !== "").join(" · ");
                        }

                        width: ListView.view.width
                        text: model.name
                        Accessible.description: details
                        onClicked: main.openSettings()

                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing * 2

                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                                Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                                source: device.model.iconName
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                PC3.Label {
                                    Layout.fillWidth: true
                                    text: device.model.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.bold: device.model.connected
                                }
                                PC3.Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: device.details
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font: Kirigami.Theme.smallFont
                                    opacity: 0.75
                                }
                            }
                        }
                    }
                }
            }

            PlasmaExtras.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: !bluetooth.enabled || list.count === 0
                iconName: bluetooth.enabled ? "network-bluetooth-symbolic" : "network-bluetooth-inactive-symbolic"
                text: {
                    if (!bluetooth.available) {
                        return i18nd(main.domain, "No Bluetooth adapters available");
                    }
                    return bluetooth.enabled ? i18nd(main.domain, "No devices paired") : i18nd(main.domain, "Bluetooth is disabled");
                }
            }
        }
    }

    PlasmaCore.Action {
        id: configureAction
        text: i18ndc(main.domain, "@action:inmenu", "Configure &Bluetooth…")
        icon.name: "configure"
        onTriggered: main.openSettings()
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
