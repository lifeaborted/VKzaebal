import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    x: 0
    y: parent ? (parent.height - height) : 0
    width: parent ? parent.width : 360
    height: parent ? Math.min(parent.height * 0.78, 540) : 520
    padding: 0
    z: 5000
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#222530"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderGlass: (typeof window !== "undefined" && window.colBorderGlass) ? window.colBorderGlass : "#24FFFFFF"
    readonly property color colAccent: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#7C8290"

    function contrastText(c) {
        if (typeof window !== "undefined" && window.contrastOn) return window.contrastOn(c)
        var col = Qt.color(c)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        return (0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)) > 0.1855 ? "#0B0C10" : "#F5F6F8"
    }

    property var bandFrequencies: ["31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
    property var bandGains: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property string activePreset: player.equalizerPreset || "Flat"

    function refreshGains() {
        var gains = player.getEqualizerBands()
        if (gains && gains.length >= 10) {
            bandGains = gains
        }
        activePreset = player.equalizerPreset
    }

    onOpened: refreshGains()

    background: Rectangle {
        color: root.colBgSurface
        radius: 24
        border.color: root.colBorderGlass
        border.width: 1
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 220; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 180; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.96; duration: 180; easing.type: Easing.InCubic }
        }
    }

    contentItem: ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 14
        anchors.bottomMargin: 24
        spacing: 12

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 38
            height: 4
            radius: 2
            color: "#33FFFFFF"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: "Эквалайзер"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    color: root.colTextPrimary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: player.isEqualizerEnabled ? "Активен" : "Выключен"
                    font.pixelSize: 12
                    color: player.isEqualizerEnabled ? root.colAccent : root.colTextSubdued
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            ArgonSwitch {
                id: eqSwitch
                checked: player.isEqualizerEnabled
                onToggled: function(v) { player.setEqualizerEnabled(v) }
            }

            Item {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48

                Rectangle {
                    anchors.centerIn: parent
                    width: 36
                    height: 36
                    radius: 18
                    color: Qt.rgba(1, 1, 1, 0.08)
                    border.color: root.colBorderShell

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 14
                        color: root.colTextSecondary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.close()
                }
            }
        }

        // Пресеты
        Flickable {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            contentWidth: presetRow.implicitWidth + 8
            contentHeight: height
            boundsBehavior: Flickable.StopAtBounds
            synchronousDrag: true
            maximumFlickVelocity: 8500
            flickDeceleration: 2100
            clip: true

            RowLayout {
                id: presetRow
                spacing: 8
                height: parent.height

                Repeater {
                    model: [
                        { id: "Flat", name: "Прямой" },
                        { id: "Bass Boost", name: "Бас" },
                        { id: "Rock", name: "Рок" },
                        { id: "Vocal Boost", name: "Вокал" },
                        { id: "Electronic", name: "Электроника" },
                        { id: "Classical", name: "Классика" }
                    ]

                    delegate: Rectangle {
                        height: 34
                        width: chipTxt.implicitWidth + 24
                        radius: 17
                        color: root.activePreset === modelData.id ? root.colAccent : Qt.rgba(1, 1, 1, 0.07)
                        border.color: root.activePreset === modelData.id ? root.colAccent : root.colBorderShell

                        Text {
                            id: chipTxt
                            anchors.centerIn: parent
                            text: modelData.name
                            font.pixelSize: 12
                            font.weight: root.activePreset === modelData.id ? Font.DemiBold : Font.Normal
                            color: root.activePreset === modelData.id ? root.contrastText(root.colAccent) : root.colTextSecondary
                        }

                        MouseArea {
                            anchors.fill: parent
                            anchors.topMargin: -7
                            anchors.bottomMargin: -7
                            onClicked: {
                                player.triggerHaptic()
                                root.activePreset = modelData.id
                                player.applyPreset(modelData.id)
                                root.refreshGains()
                            }
                        }
                    }
                }
            }
        }

        // 10 полос
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 16
            color: Qt.rgba(1, 1, 1, 0.04)
            border.color: root.colBorderShell

            RowLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 2

                Repeater {
                    model: 10

                    delegate: ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 4

                        Text {
                            text: (Math.round(root.bandGains[modelData]) > 0 ? "+" : "") + Math.round(root.bandGains[modelData])
                            font.pixelSize: 10
                            color: Math.abs(root.bandGains[modelData]) > 0.1 ? root.colAccent : root.colTextSubdued
                            Layout.alignment: Qt.AlignHCenter
                            font.features: ({ "tnum": 1 })
                        }

                        Slider {
                            id: bandSlider
                            Layout.fillHeight: true
                            Layout.alignment: Qt.AlignHCenter
                            orientation: Qt.Vertical
                            from: -12.0
                            to: 12.0
                            stepSize: 0.5
                            value: root.bandGains[modelData] !== undefined ? root.bandGains[modelData] : 0.0

                            background: Rectangle {
                                x: bandSlider.leftPadding + bandSlider.availableWidth / 2 - width / 2
                                y: bandSlider.topPadding
                                implicitWidth: 4
                                implicitHeight: 160
                                width: implicitWidth
                                height: bandSlider.availableHeight
                                radius: 2
                                color: "#22FFFFFF"

                                Rectangle {
                                    width: parent.width
                                    height: Math.abs(bandSlider.visualPosition - 0.5) * parent.height
                                    y: Math.min(bandSlider.visualPosition, 0.5) * parent.height
                                    color: root.colAccent
                                    radius: 2
                                }
                            }

                            handle: Rectangle {
                                x: bandSlider.leftPadding + bandSlider.availableWidth / 2 - width / 2
                                y: bandSlider.topPadding + bandSlider.visualPosition * (bandSlider.availableHeight - height)
                                implicitWidth: 16
                                implicitHeight: 16
                                radius: 8
                                color: root.colTextPrimary
                                border.color: root.colAccent
                                border.width: 2
                            }

                            onMoved: {
                                var g = Math.round(value * 2) / 2
                                player.setEqualizerBand(modelData, g)
                                var copy = root.bandGains.slice()
                                copy[modelData] = g
                                root.bandGains = copy
                                root.activePreset = "Custom"
                            }
                        }

                        Text {
                            text: root.bandFrequencies[modelData]
                            font.pixelSize: 10
                            color: root.colTextSecondary
                            Layout.alignment: Qt.AlignHCenter
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }
        }

        // Кнопки действий
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 14
                color: Qt.rgba(1, 1, 1, 0.08)
                border.color: root.colBorderShell

                Text {
                    anchors.centerIn: parent
                    text: "Сбросить"
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: root.colTextPrimary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.resetEqualizer()
                        root.refreshGains()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 14
                color: root.colAccent

                Text {
                    anchors.centerIn: parent
                    text: "Готово"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: root.contrastText(root.colAccent)
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        root.close()
                    }
                }
            }
        }
    }
}
