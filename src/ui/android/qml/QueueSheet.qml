import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    x: 0
    y: parent ? (parent.height - height) : 0
    width: parent ? parent.width : 360
    height: Math.min(620, parent ? parent.height * 0.78 : 520)
    padding: 0
    z: 5000
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgCard: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#222530"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderGlass: (typeof window !== "undefined" && window.colBorderGlass) ? window.colBorderGlass : "#24FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colAccent: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colAccentDanger: "#E05353"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#7C8290"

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
        id: contentCol
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 14
        anchors.bottomMargin: 16
        spacing: 10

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
                    text: "Далее в очереди"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    color: root.colTextPrimary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: (player.upNextTracks && player.upNextTracks.length > 0)
                          ? ("Треков: " + player.upNextTracks.length)
                          : "Очередь пуста"
                    font.pixelSize: 12
                    color: root.colTextSecondary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                visible: player.upNextTracks && player.upNextTracks.length > 0
                Layout.preferredHeight: 38
                Layout.preferredWidth: clearRow.implicitWidth + 24
                radius: 19
                color: clearMouse.pressed ? "#33E05353" : Qt.rgba(1, 1, 1, 0.06)
                border.color: clearMouse.pressed ? root.colAccentDanger : root.colBorderShell

                RowLayout {
                    id: clearRow
                    anchors.centerIn: parent
                    spacing: 6

                    ArgonIcon {
                        name: "trash"
                        size: 13
                        color: root.colAccentDanger
                    }

                    Text {
                        text: "Очистить"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: root.colAccentDanger
                    }
                }

                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    anchors.topMargin: -5
                    anchors.bottomMargin: -5
                    onClicked: {
                        player.triggerHaptic()
                        player.clearUpNextQueue()
                    }
                }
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

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.colBorderInner
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 320)
                visible: !player.upNextTracks || player.upNextTracks.length === 0
                spacing: 12

                ArgonIcon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "queue"
                    size: 50
                    color: root.colAccent
                    opacity: 0.55
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Очередь пуста"
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: root.colTextPrimary
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    text: "Воспроизведение остановится после текущего трека."
                    font.pixelSize: 13
                    color: root.colTextSecondary
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }

            ListView {
                id: queueList
                anchors.fill: parent
                visible: player.upNextTracks && player.upNextTracks.length > 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                synchronousDrag: true
                maximumFlickVelocity: 8500
                flickDeceleration: 2100
                cacheBuffer: 960
                pressDelay: 45
                spacing: 2
                model: player.upNextTracks

                delegate: Rectangle {
                    id: itemRoot
                    width: queueList.width
                    height: 58
                    radius: 12
                    color: trackArea.pressed ? Qt.rgba(1, 1, 1, 0.06) : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 0
                        spacing: 10

                        Text {
                            text: (index + 1)
                            font.pixelSize: 12
                            color: index === 0 ? root.colAccent : root.colTextSubdued
                            Layout.preferredWidth: 20
                            horizontalAlignment: Text.AlignHCenter
                            font.features: ({ "tnum": 1 })
                        }

                        Rectangle {
                            Layout.preferredWidth: 42
                            Layout.preferredHeight: 42
                            radius: 8
                            color: root.colBgHighlight
                            border.color: root.colBorderShell
                            clip: true

                            Image {
                                id: thumbImg
                                anchors.fill: parent
                                source: modelData.coverUrl || ""
                                sourceSize: Qt.size(96, 96)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                visible: source !== "" && status === Image.Ready
                            }

                            ArgonIcon {
                                anchors.centerIn: parent
                                visible: !thumbImg.visible
                                name: "disc"
                                size: 18
                                color: root.colTextSubdued
                            }

                            SourceBadge {
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                anchors.margins: 2
                                sourceName: modelData.source || ""
                                badgeSize: 10
                                visible: (modelData.source || "") !== ""
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: modelData.title || "Трек"
                                font.pixelSize: 14
                                font.weight: Font.Medium
                                color: root.colTextPrimary
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            Text {
                                text: modelData.artist || "Неизвестный исполнитель"
                                font.pixelSize: 12
                                color: root.colTextSecondary
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                        }

                        Text {
                            text: modelData.duration || ""
                            font.pixelSize: 11
                            color: root.colTextSubdued
                            font.features: ({ "tnum": 1 })
                        }

                        Item {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48

                            Rectangle {
                                anchors.centerIn: parent
                                width: 32
                                height: 32
                                radius: 16
                                color: removeArea.pressed ? "#33E05353" : "transparent"

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "close"
                                    size: 14
                                    color: removeArea.pressed ? root.colAccentDanger : root.colTextSubdued
                                }
                            }

                            MouseArea {
                                id: removeArea
                                anchors.fill: parent
                                onClicked: {
                                    player.triggerHaptic()
                                    player.removeQueueTrack(modelData.queueIndex)
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: trackArea
                        anchors.fill: parent
                        anchors.rightMargin: 48
                        onClicked: {
                            player.triggerHaptic()
                            player.playQueueTrack(modelData.queueIndex)
                            root.close()
                        }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.leftMargin: 78
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        height: 1
                        color: root.colBorderInner
                    }
                }
            }
        }
    }
}
