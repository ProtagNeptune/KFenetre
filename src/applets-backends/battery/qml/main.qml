/*
    SPDX-FileCopyrightText: 2011 Sebastian Kügler <sebas@kde.org>
    SPDX-FileCopyrightText: 2011 Viranch Mehta <viranch.mehta@gmail.com>
    SPDX-FileCopyrightText: 2012-2013 Daniel Nicoletti <dantti12@gmail.com>
    SPDX-FileCopyrightText: 2013-2015 Kai Uwe Broulik <kde@privat.broulik.de>
    SPDX-FileCopyrightText: 2021-2022 ivan tkachenko <me@ratijas.tk>
    SPDX-FileCopyrightText: 2023 Natalie Clarius <natalie.clarius@kde.org>
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: LGPL-2.0-or-later
*/
// The battery widget of powerdevil, reduced to what Windows offers: charge, power mode and keeping the PC awake. Texts
// that powerdevil also has use its translation domain.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

import plasma.applet.org.kfenetre.battery

PlasmoidItem {
    id: main

    readonly property string domain: "plasma_applet_org.kde.plasma.battery"
    readonly property bool fullyCharged: battery.hasBattery && battery.pluggedIn && !battery.charging && battery.percent >= 99

    BatteryControl {
        id: battery
    }

    function formatMinutes(minutes: int): string {
        const hours = Math.floor(minutes / 60);
        const rest = String(minutes % 60).padStart(2, "0");
        return hours + ":" + rest;
    }

    // Same icon names as BatteryIcon.qml of plasma-workspace.
    function batteryIcon(): string {
        const level = Math.max(0, Math.min(10, Math.floor((battery.percent + 5) / 10)));
        return "battery-" + String(level * 10).padStart(3, "0") + (battery.pluggedIn ? "-charging" : "") + "-symbolic";
    }

    function stateText(): string {
        if (battery.percent < 0) {
            return i18ndc(domain, "@info:status", "Battery level unknown");
        }
        if (fullyCharged) {
            return i18nd(domain, "Fully Charged");
        }
        if (battery.charging) {
            return i18nd(domain, "Battery at %1%, Charging", battery.percent);
        }
        if (battery.pluggedIn) {
            return i18nd(domain, "Battery at %1%, not Charging", battery.percent);
        }
        return i18nd(domain, "Battery at %1%", battery.percent);
    }

    function remainingText(): string {
        if (battery.remainingMinutes <= 0) {
            return "";
        }
        const time = formatMinutes(battery.remainingMinutes);
        return battery.charging
            ? i18ndc(domain, "time until fully charged - HH:MM", "%1 until fully charged", time)
            : i18ndc(domain, "remaining time left of battery usage - HH:MM", "%1 remaining", time);
    }

    onExpandedChanged: {
        if (expanded) {
            battery.refresh();
        }
    }

    switchWidth: Kirigami.Units.gridUnit * 10
    switchHeight: Kirigami.Units.gridUnit * 10

    Plasmoid.title: battery.hasBattery ? i18nd(domain, "Power & Battery") : i18nd(domain, "Power Management")
    Plasmoid.status: battery.keepAwake || (battery.hasBattery && !fullyCharged) ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus
    Plasmoid.icon: {
        if (battery.hasBattery) {
            return batteryIcon();
        }
        return battery.keepAwake ? "system-suspend-inhibited" : "speedometer";
    }

    toolTipMainText: battery.hasBattery ? stateText() : Plasmoid.title
    toolTipSubText: {
        const lines = [];
        if (!battery.hasBattery) {
            lines.push(i18nd(domain, "No Batteries Available"));
        } else if (remainingText() !== "") {
            lines.push(remainingText());
        }
        lines.push(battery.keepAwake
            ? i18nd(domain, "Automatic sleep and screen locking are disabled; middle-click to re-enable")
            : i18nd(domain, "Middle-click to disable automatic sleep and screen locking"));
        return lines.join("\n");
    }

    compactRepresentation: MouseArea {
        property bool wasExpanded: false

        Layout.minimumWidth: height
        Layout.minimumHeight: width

        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        Accessible.name: Plasmoid.title
        Accessible.role: Accessible.Button

        onPressed: mouse => {
            wasExpanded = main.expanded;
        }
        onClicked: mouse => {
            if (mouse.button === Qt.MiddleButton) {
                battery.setKeepAwake(!battery.keepAwake);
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
        Layout.minimumHeight: Kirigami.Units.gridUnit * 10
        Layout.preferredWidth: Kirigami.Units.gridUnit * 20
        Layout.preferredHeight: content.implicitHeight + Kirigami.Units.gridUnit * 2

        contentItem: Item {
            ColumnLayout {
                id: content

                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: Kirigami.Units.largeSpacing
                }
                spacing: Kirigami.Units.largeSpacing

                RowLayout {
                    Layout.fillWidth: true
                    visible: battery.hasBattery
                    spacing: Kirigami.Units.gridUnit

                    Kirigami.Icon {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                        Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                        source: battery.hasBattery ? main.batteryIcon() : ""
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing

                        PC3.Label {
                            Layout.fillWidth: true
                            text: main.stateText()
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                        PC3.ProgressBar {
                            Layout.fillWidth: true
                            from: 0
                            to: 100
                            value: Math.max(0, battery.percent)
                        }
                        PC3.Label {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: main.remainingText()
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                        }
                        PC3.Label {
                            Layout.fillWidth: true
                            visible: battery.health >= 0
                            text: i18n("Battery health: %1%", battery.health)
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                        }
                        PC3.Label {
                            Layout.fillWidth: true
                            visible: battery.batterySaver
                            text: i18n("Energy saver is on")
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                        }
                    }
                }

                PC3.Label {
                    Layout.fillWidth: true
                    visible: battery.powerModeAvailable
                    text: i18n("Power mode")
                    textFormat: Text.PlainText
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: battery.powerModeAvailable
                    spacing: Kirigami.Units.smallSpacing

                    Repeater {
                        model: [
                            { label: i18n("Efficiency"), iconName: "battery-profile-powersave-symbolic" },
                            { label: i18n("Balanced"), iconName: "speedometer" },
                            { label: i18n("Performance"), iconName: "battery-profile-performance-symbolic" },
                        ]

                        PC3.Button {
                            id: modeButton

                            required property int index
                            required property var modelData

                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            icon.name: modelData.iconName
                            text: modelData.label
                            // Three long names (German, Russian, Finnish...) do not fit next to their icons
                            display: PC3.AbstractButton.TextUnderIcon
                            font: Kirigami.Theme.smallFont
                            down: battery.powerMode === index ? true : undefined
                            Accessible.checkable: true
                            Accessible.checked: battery.powerMode === index
                            onClicked: battery.setPowerMode(index)

                            PC3.ToolTip {
                                text: modeButton.text
                            }
                        }
                    }
                }

                PC3.Switch {
                    id: awakeSwitch
                    Layout.fillWidth: true
                    text: i18n("Block sleep and screen locking")
                    checked: battery.keepAwake
                    onToggled: {
                        battery.setKeepAwake(checked);
                        checked = Qt.binding(() => battery.keepAwake);
                    }
                }
            }
        }
    }

    PlasmaCore.Action {
        id: configureAction
        text: i18nd(main.domain, "&Configure Power Management…")
        icon.name: "configure"
        onTriggered: Qt.openUrlExternally("ms-settings:powersleep")
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
