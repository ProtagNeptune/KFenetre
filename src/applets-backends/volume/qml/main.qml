/*
    SPDX-FileCopyrightText: 2014-2015 Harald Sitter <sitter@kde.org>
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/
// The volume widget of plasma-pa, reduced to what Core Audio offers. Texts that plasma-pa also has use its translation
// domain, so its catalogues translate them when they are installed.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

import plasma.applet.org.kfenetre.volume

PlasmoidItem {
    id: main

    readonly property string domain: "plasma_applet_org.kde.plasma.volume"
    property int currentTab: 0

    VolumeControl {
        id: volumeControl
        detailed: main.expanded
    }

    switchWidth: Kirigami.Units.gridUnit * 14
    switchHeight: Kirigami.Units.gridUnit * 8

    Plasmoid.title: i18nd(domain, "Audio Volume")
    Plasmoid.status: volumeControl.available ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus
    Plasmoid.icon: {
        if (!volumeControl.available || volumeControl.muted || volumeControl.percent <= 0) {
            return "audio-volume-muted-symbolic";
        }
        if (volumeControl.percent <= 25) {
            return "audio-volume-low-symbolic";
        }
        if (volumeControl.percent <= 75) {
            return "audio-volume-medium-symbolic";
        }
        return "audio-volume-high-symbolic";
    }

    toolTipMainText: {
        if (!volumeControl.available) {
            return Plasmoid.title;
        }
        return volumeControl.muted ? i18nd(domain, "Audio Muted") : i18nd(domain, "Volume at %1%", volumeControl.percent);
    }
    toolTipSubText: {
        if (!volumeControl.available) {
            return i18nd(domain, "No output or input devices found");
        }
        return [
            volumeControl.deviceName,
            volumeControl.muted ? i18nd(domain, "Middle-click to unmute") : i18nd(domain, "Middle-click to mute all audio"),
            i18nd(domain, "Scroll to adjust volume"),
        ].join("\n");
    }
    toolTipTextFormat: Text.PlainText

    compactRepresentation: MouseArea {
        property int wheelDelta: 0
        property bool wasExpanded: false

        Layout.minimumWidth: height
        Layout.minimumHeight: width

        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        Accessible.name: Plasmoid.title
        Accessible.role: Accessible.Button

        onPressed: mouse => {
            if (mouse.button === Qt.LeftButton) {
                wasExpanded = main.expanded;
            } else {
                volumeControl.toggleMuted();
            }
        }
        onClicked: mouse => {
            if (mouse.button === Qt.LeftButton) {
                main.expanded = !wasExpanded;
            }
        }
        onWheel: wheel => {
            wheelDelta += (wheel.inverted ? -1 : 1) * (wheel.angleDelta.y ? wheel.angleDelta.y : -wheel.angleDelta.x);
            const steps = Math.trunc(wheelDelta / 120);
            if (steps !== 0) {
                wheelDelta -= steps * 120;
                volumeControl.changePercent(steps * ((wheel.modifiers & Qt.ShiftModifier) ? 1 : 5));
            }
        }

        Kirigami.Icon {
            anchors.fill: parent
            source: Plasmoid.icon
            active: parent.containsMouse
        }
    }

    fullRepresentation: PlasmaExtras.Representation {
        Layout.minimumWidth: main.switchWidth
        Layout.minimumHeight: main.switchHeight
        Layout.preferredWidth: Kirigami.Units.gridUnit * 20
        Layout.preferredHeight: Kirigami.Units.gridUnit * 21

        collapseMarginsHint: true

        header: PlasmaExtras.PlasmoidHeading {
            // The tab bar touches the bottom border of the heading.
            bottomPadding: -bottomInset

            contentItem: PC3.TabBar {
                currentIndex: main.currentTab
                onCurrentIndexChanged: main.currentTab = currentIndex

                PC3.TabButton {
                    text: i18nd(main.domain, "Devices")
                }
                PC3.TabButton {
                    text: i18nd(main.domain, "Applications")
                }
            }
        }

        contentItem: Item {
            PC3.ScrollView {
                anchors.fill: parent

                PC3.ScrollBar.horizontal.policy: PC3.ScrollBar.AlwaysOff

                contentItem: Flickable {
                    id: flickable
                    contentWidth: width
                    contentHeight: layout.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    ColumnLayout {
                        id: layout
                        width: flickable.width
                        spacing: 0

                        PlasmaExtras.ListSectionHeader {
                            Layout.fillWidth: true
                            visible: main.currentTab === 0 && volumeControl.outputs.count > 0
                            text: i18ndc(main.domain, "@title:group listview section header", "Output Devices")
                        }

                        Repeater {
                            model: volumeControl.outputs

                            AudioItem {
                                Layout.fillWidth: true
                                visible: main.currentTab === 0
                                audioModel: volumeControl.outputs
                            }
                        }

                        PlasmaExtras.ListSectionHeader {
                            Layout.fillWidth: true
                            visible: main.currentTab === 0 && volumeControl.inputs.count > 0
                            text: i18ndc(main.domain, "@title:group listview section header", "Input Devices")
                        }

                        Repeater {
                            model: volumeControl.inputs

                            AudioItem {
                                Layout.fillWidth: true
                                visible: main.currentTab === 0
                                audioModel: volumeControl.inputs
                                isInput: true
                            }
                        }

                        Repeater {
                            model: volumeControl.streams

                            AudioItem {
                                Layout.fillWidth: true
                                visible: main.currentTab === 1
                                audioModel: volumeControl.streams
                                isStream: true
                            }
                        }
                    }
                }
            }

            PlasmaExtras.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 4
                visible: main.currentTab === 0
                    ? volumeControl.outputs.count === 0 && volumeControl.inputs.count === 0
                    : volumeControl.streams.count === 0
                iconName: main.currentTab === 0 ? "audio-volume-muted" : "edit-none"
                text: main.currentTab === 0
                    ? i18nd(main.domain, "No output or input devices found")
                    : i18nd(main.domain, "No applications playing or recording audio")
            }
        }
    }

    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            text: i18n("Open Volume Mixer")
            icon.name: "view-media-equalizer"
            onTriggered: Qt.openUrlExternally("ms-settings:apps-volume")
        }
    ]

    PlasmaCore.Action {
        id: configureAction
        text: i18nd(main.domain, "&Configure Audio Devices…")
        icon.name: "configure"
        onTriggered: Qt.openUrlExternally("ms-settings:sound")
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
