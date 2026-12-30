/*
    SPDX-FileCopyrightText: 2013-2017 Jan Grulich <jgrulich@redhat.com>
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/
// The network widget of plasma-nm, reduced to what Windows offers. It connects to networks that Windows already knows;
// for any other network the Windows settings page asks for the password, so none ever passes through here. Texts that
// plasma-nm also has use its translation domain.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

import plasma.applet.org.kfenetre.network

PlasmoidItem {
    id: main

    readonly property string domain: "plasma_applet_org.kde.plasma.networkmanagement"

    NetworkControl {
        id: network
        detailed: main.expanded
        onSettingsNeeded: Qt.openUrlExternally("ms-settings:network-wifi")
    }

    // Same names and limits as plasma-nm.
    function wifiIcon(strength: int, secure: bool): string {
        let level = 0;
        if (strength > 80) {
            level = 100;
        } else if (strength > 60) {
            level = 80;
        } else if (strength > 40) {
            level = 60;
        } else if (strength > 20) {
            level = 40;
        } else if (strength > 0) {
            level = 20;
        }
        return "network-wireless-" + level + (secure ? "-locked" : "");
    }

    function statusText(): string {
        if (network.ethernetIsPrimary || network.wifiConnected) {
            const name = network.ethernetIsPrimary ? network.ethernetName : network.wifiName;
            const status = network.internet ? i18n("Connected") : i18n("Connected, no internet access");
            return name !== "" ? name + "\n" + status : status;
        }
        if (network.wifiConnecting) {
            return i18n("Connecting…");
        }
        if (network.wifiAvailable && !network.wifiEnabled) {
            return i18nd(domain, "Wi-Fi is deactivated");
        }
        return i18n("Not connected");
    }

    switchWidth: Kirigami.Units.gridUnit * 10
    switchHeight: Kirigami.Units.gridUnit * 10

    Plasmoid.title: i18nd(domain, "Networks")
    Plasmoid.status: network.ethernetConnected || network.wifiAvailable ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.PassiveStatus
    Plasmoid.icon: {
        if (network.ethernetIsPrimary) {
            return "network-wired-activated";
        }
        if (network.wifiConnected) {
            return wifiIcon(network.wifiSignal, false);
        }
        if (network.wifiAvailable) {
            return network.wifiEnabled ? "network-wireless-disconnected" : "network-wireless-off";
        }
        return "network-wired-disconnected";
    }

    toolTipMainText: Plasmoid.title
    toolTipSubText: statusText()
    toolTipTextFormat: Text.PlainText

    compactRepresentation: MouseArea {
        property bool wasExpanded: false

        Layout.minimumWidth: height
        Layout.minimumHeight: width

        hoverEnabled: true
        Accessible.name: Plasmoid.title
        Accessible.description: main.toolTipSubText
        Accessible.role: Accessible.Button

        onPressed: wasExpanded = main.expanded
        onClicked: main.expanded = !wasExpanded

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
        Layout.preferredHeight: Kirigami.Units.gridUnit * 21

        collapseMarginsHint: true

        header: PlasmaExtras.PlasmoidHeading {
            visible: network.wifiAvailable

            contentItem: RowLayout {
                PC3.Switch {
                    id: wifiSwitch
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                    text: i18nd(main.domain, "Enable Wi-Fi")
                    icon.name: "network-wireless-on"
                    enabled: network.wifiSwitchable
                    checked: network.wifiEnabled
                    onToggled: {
                        network.setWifiEnabled(checked);
                        checked = Qt.binding(() => network.wifiEnabled);
                    }
                }
            }
        }

        contentItem: ColumnLayout {
            spacing: 0

            NetworkItem {
                Layout.fillWidth: true
                visible: network.ethernetConnected
                title: network.ethernetName !== "" ? network.ethernetName : i18n("Ethernet")
                subtitle: i18n("Ethernet, connected")
                iconName: "network-wired-activated"
                onActionTriggered: Qt.openUrlExternally("ms-settings:network-ethernet")
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                PC3.ScrollView {
                    anchors.fill: parent
                    visible: network.wifiEnabled && list.count > 0

                    PC3.ScrollBar.horizontal.policy: PC3.ScrollBar.AlwaysOff

                    contentItem: ListView {
                        id: list
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: network.networks

                        delegate: NetworkItem {
                            required property var model

                            width: ListView.view.width
                            title: model.name
                            subtitle: {
                                if (model.connected) {
                                    return network.internet || network.ethernetIsPrimary ? i18n("Connected") : i18n("Connected, no internet access");
                                }
                                return model.saved ? i18n("Saved") : "";
                            }
                            iconName: main.wifiIcon(model.signalStrength, model.secure)
                            actionIcon: model.connected ? "network-disconnect" : "network-connect"
                            actionText: {
                                if (model.connected) {
                                    return i18nd(main.domain, "Disconnect");
                                }
                                return model.saved ? i18nd(main.domain, "Connect") : i18n("Connect…");
                            }
                            onActionTriggered: {
                                if (model.connected) {
                                    network.disconnectWifi();
                                } else {
                                    network.connectTo(model.networkId);
                                }
                            }
                        }
                    }
                }

                PlasmaExtras.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 4
                    visible: !network.wifiEnabled || list.count === 0
                    iconName: {
                        if (!network.wifiAvailable) {
                            return network.ethernetConnected ? "" : "network-wired-disconnected";
                        }
                        return network.wifiEnabled ? "network-wireless-on" : "network-wireless-off";
                    }
                    text: {
                        if (!network.wifiAvailable) {
                            return network.ethernetConnected ? "" : i18nd(main.domain, "No available connections");
                        }
                        if (!network.wifiEnabled) {
                            return i18nd(main.domain, "Wi-Fi is deactivated");
                        }
                        if (network.locationDenied) {
                            return i18n("Windows does not allow listing Wi-Fi networks");
                        }
                        return i18nd(main.domain, "Looking for Wi-Fi networks");
                    }
                    explanation: network.wifiEnabled && network.locationDenied
                        ? i18n("Turn on location access for desktop apps in the Windows privacy settings.")
                        : ""
                    helpfulAction: network.wifiEnabled && network.locationDenied ? locationAction : null
                }
            }
        }
    }

    Kirigami.Action {
        id: locationAction
        icon.name: "configure"
        text: i18n("Open Location Settings")
        onTriggered: Qt.openUrlExternally("ms-settings:privacy-location")
    }

    PlasmaCore.Action {
        id: configureAction
        text: i18nd(main.domain, "&Configure Network Connections…")
        icon.name: "configure"
        onTriggered: Qt.openUrlExternally("ms-settings:network-status")
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
