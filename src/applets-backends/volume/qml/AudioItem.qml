/*
    SPDX-FileCopyrightText: 2014-2015 Harald Sitter <sitter@kde.org>
    SPDX-FileCopyrightText: 2019 Sefa Eyeoglu <contact@scrumplex.net>
    SPDX-FileCopyrightText: 2022 ivan (@ratijas) tkachenko <me@ratijas.tk>
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/
// One device or application, laid out like ListItemBase.qml of plasma-pa.

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3

PC3.ItemDelegate {
    id: item

    readonly property string domain: "plasma_applet_org.kde.plasma.volume"

    required property int index
    required property var model
    // The AudioModel this row belongs to
    property var audioModel: null
    property bool isStream: false
    property bool isInput: false
    readonly property string label: isStream && model.isSystemSounds ? i18n("Notification Sounds") : model.name
    readonly property bool canChooseDefault: !isStream && audioModel !== null && audioModel.count > 1

    background.visible: highlighted
    highlighted: activeFocus
    hoverEnabled: false
    activeFocusOnTab: true

    Accessible.name: label
    Accessible.description: percentText.text

    // Same names and limits as AudioIcon in plasma-pa.
    function volumeIcon(): string {
        const prefix = isInput ? "microphone-sensitivity" : "audio-volume";
        if (model.muted || model.percent <= 0) {
            return prefix + "-muted-symbolic";
        }
        if (model.percent <= 25) {
            return prefix + "-low-symbolic";
        }
        if (model.percent <= 75) {
            return prefix + "-medium-symbolic";
        }
        return prefix + "-high-symbolic";
    }

    function toggleMuted(): void {
        audioModel.setMuted(index, !model.muted);
    }

    function changePercent(delta: int): void {
        audioModel.setPercent(index, model.percent + delta);
    }

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_M:
        case Qt.Key_Space:
            toggleMuted();
            break;
        case Qt.Key_Left:
            changePercent(-5);
            break;
        case Qt.Key_Right:
            changePercent(5);
            break;
        case Qt.Key_Return:
            if (canChooseDefault) {
                audioModel.setDefault(index);
            }
            break;
        default:
            return;
        }
        event.accepted = true;
    }

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.Icon {
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
            visible: item.isStream
            source: item.isStream ? (item.model.isSystemSounds ? "preferences-desktop-sound" : item.model.iconSource) : ""
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            PC3.RadioButton {
                Layout.fillWidth: true
                visible: item.canChooseDefault
                text: item.label
                checked: item.model.isDefault
                activeFocusOnTab: false
                // Clicking only asks Windows; the mark follows when the default device has changed.
                onClicked: {
                    item.audioModel.setDefault(item.index);
                    checked = Qt.binding(() => item.model.isDefault);
                }
            }

            PC3.Label {
                Layout.fillWidth: true
                visible: !item.canChooseDefault
                text: item.label
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                PC3.ToolButton {
                    id: muteButton
                    icon.name: item.volumeIcon()
                    display: PC3.AbstractButton.IconOnly
                    text: item.model.muted ? i18ndc(item.domain, "@action:button", "Unmute") : i18ndc(item.domain, "@action:button", "Mute")
                    activeFocusOnTab: false
                    onClicked: item.toggleMuted()

                    PC3.ToolTip {
                        text: muteButton.text
                    }
                }

                PC3.Slider {
                    id: slider
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    stepSize: 1
                    value: item.model.percent
                    opacity: item.model.muted ? 0.5 : 1
                    activeFocusOnTab: false
                    wheelEnabled: false
                    Accessible.name: i18ndc(item.domain, "Accessibility data on volume slider", "Adjust volume for %1", item.label)

                    onMoved: item.audioModel.setPercent(item.index, Math.round(value))
                    // While pressed, keep the user's position; follow Windows again afterwards.
                    onPressedChanged: {
                        if (pressed) {
                            value = value;
                        } else {
                            value = Qt.binding(() => item.model.percent);
                        }
                    }

                    WheelHandler {
                        property int wheelDelta: 0

                        orientation: Qt.Vertical | Qt.Horizontal
                        acceptedButtons: Qt.NoButton
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: wheel => {
                            wheelDelta += (wheel.angleDelta.y || -wheel.angleDelta.x) * (wheel.inverted ? -1 : 1);
                            const steps = Math.trunc(wheelDelta / 120);
                            if (steps !== 0) {
                                wheelDelta -= steps * 120;
                                item.changePercent(steps * 5);
                            }
                        }
                    }
                }

                PC3.Label {
                    id: percentText
                    Layout.minimumWidth: Math.ceil(percentMetrics.advanceWidth)
                    horizontalAlignment: Text.AlignRight
                    text: i18ndc(item.domain, "volume percentage", "%1%", item.model.percent)
                    textFormat: Text.PlainText
                }

                TextMetrics {
                    id: percentMetrics
                    font: percentText.font
                    text: i18ndc(item.domain, "only used for sizing, should be widest possible string", "100%")
                }
            }
        }
    }
}
