/*
    SPDX-FileCopyrightText: 2011 Sebastian Kügler <sebas@kde.org>
    SPDX-FileCopyrightText: 2011 Viranch Mehta <viranch.mehta@gmail.com>
    SPDX-FileCopyrightText: 2012-2013 Daniel Nicoletti <dantti12@gmail.com>
    SPDX-FileCopyrightText: 2013-2015 Kai Uwe Broulik <kde@privat.broulik.de>
    SPDX-FileCopyrightText: 2021-2022 ivan tkachenko <me@ratijas.tk>
    SPDX-FileCopyrightText: 2024 Natalie Clarius <natalie.clarius@kde.org>
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: LGPL-2.0-or-later
*/
// The brightness widget of powerdevil, reduced to the screens. Texts that powerdevil also has use its translation
// domain.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

import plasma.applet.org.kfenetre.brightness

PlasmoidItem {
    id: main

    readonly property string domain: "plasma_applet_org.kde.plasma.brightness"

    BrightnessControl {
        id: brightness
    }

    onExpandedChanged: {
        if (expanded) {
            brightness.refresh();
        }
    }

    switchWidth: Kirigami.Units.gridUnit * 10
    switchHeight: Kirigami.Units.gridUnit * 10

    Plasmoid.title: i18n("Brightness")
    Plasmoid.status: brightness.available ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus
    Plasmoid.icon: "brightness-high-symbolic"

    toolTipMainText: Plasmoid.title
    toolTipSubText: brightness.available
        ? i18nd(domain, "Screen brightness at %1%", brightness.percent) + "\n" + i18nd(domain, "Scroll to adjust screen brightness")
        : i18n("No screen with adjustable brightness")

    compactRepresentation: MouseArea {
        property int wheelDelta: 0
        property bool wasExpanded: false

        Layout.minimumWidth: height
        Layout.minimumHeight: width

        hoverEnabled: true
        Accessible.name: Plasmoid.title
        Accessible.role: Accessible.Button

        onPressed: wasExpanded = main.expanded
        onClicked: main.expanded = !wasExpanded
        onWheel: wheel => {
            wheelDelta += (wheel.inverted ? -1 : 1) * (wheel.angleDelta.y ? wheel.angleDelta.y : -wheel.angleDelta.x);
            const steps = Math.trunc(wheelDelta / 120);
            if (steps !== 0) {
                wheelDelta -= steps * 120;
                brightness.changePercent(steps * 5);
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
        Layout.minimumHeight: Kirigami.Units.gridUnit * 8
        Layout.preferredWidth: Kirigami.Units.gridUnit * 20
        Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 8, content.implicitHeight + Kirigami.Units.gridUnit * 2)

        contentItem: Item {
            ColumnLayout {
                id: content

                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: Kirigami.Units.largeSpacing
                }
                visible: brightness.available
                spacing: Kirigami.Units.largeSpacing

                Repeater {
                    model: brightness.displays

                    RowLayout {
                        id: display

                        required property int index
                        required property var model
                        readonly property string label: model.isInternal ? i18n("Built-in Screen") : model.name

                        Layout.fillWidth: true
                        spacing: Kirigami.Units.gridUnit

                        Kirigami.Icon {
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                            source: display.model.isInternal ? "computer-laptop" : "video-display-brightness"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing

                            RowLayout {
                                Layout.fillWidth: true

                                PC3.Label {
                                    Layout.fillWidth: true
                                    text: display.label
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                }
                                PC3.Label {
                                    text: i18ndc(main.domain, "Placeholder is brightness percentage", "%1%", display.model.percent)
                                    textFormat: Text.PlainText
                                }
                            }

                            PC3.Slider {
                                Layout.fillWidth: true
                                from: 0
                                to: 100
                                stepSize: 1
                                value: display.model.percent
                                Accessible.name: display.label

                                onMoved: brightness.displays.setPercent(display.index, Math.round(value))
                                // While pressed, keep the user's position; follow Windows again afterwards.
                                onPressedChanged: {
                                    if (pressed) {
                                        value = value;
                                    } else {
                                        value = Qt.binding(() => display.model.percent);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            PlasmaExtras.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: !brightness.available
                iconName: "video-display-brightness"
                text: i18n("No screen with adjustable brightness")
                explanation: i18n("External monitors need DDC/CI turned on in their own menu.")
            }
        }
    }

    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            text: i18ndc(main.domain, "@action:inmenu", "Configure Night Light…")
            icon.name: "redshift-status-on"
            onTriggered: Qt.openUrlExternally("ms-settings:nightlight")
        }
    ]

    PlasmaCore.Action {
        id: configureAction
        text: i18n("&Configure Display…")
        icon.name: "configure"
        onTriggered: Qt.openUrlExternally("ms-settings:display")
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
