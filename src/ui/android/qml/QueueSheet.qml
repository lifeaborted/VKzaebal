import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    x: 0
    y: parent ? (parent.height - height) : 0
    width: parent ? parent.width : 360
    height: Math.min(620, parent ? parent.height * 0.75 : 500)
    padding: 0
    z: 1100
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurface) ? window.colBgSurface : "#111116"
    readonly property color colBgCard: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#16161D"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#1F1F28"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#14FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0DFFFFFF"
    readonly property color colAccentGreen: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colAccentDanger: "#E05353"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#FFFFFF"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#8A8A96"

    background: Rectangle {
        color: root.colBgSurface
        radius: 20
        border.color: root.colBorderShell

        // Top subtle gradient accent
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 60
            radius: 20
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#1D1D28" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }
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
        anchors.topMargin: 12
        anchors.bottomMargin: 16
        spacing: 10

        // Handle
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 36
            height: 4
            radius: 2
            color: "#26FFFFFF"
            Layout.bottomMargin: 2
        }

        // Header: Title, Subtitle, "Очистить" button, Close button
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: "Далее в очереди"
                    font.pixelSize: 18
                    font.bold: true
                    color: root.colTextPrimary
                }

                Text {
                    text: (player.upNextTracks && player.upNextTracks.length > 0)
                          ? ("Треков: " + player.upNextTracks.length)
                          : "Очередь пуста"
                    font.pixelSize: 12
                    font.family: "JetBrains Mono"
                    color: root.colTextSecondary
                }
            }

            // "Очистить" button
            Rectangle {
                visible: player.upNextTracks && player.upNextTracks.length > 0
                height: 32
                width: clearRow.implicitWidth + 20
                radius: 16
                color: clearMouse.pressed ? "#33E05353" : "#1A2228"
                border.color: clearMouse.pressed ? root.colAccentDanger : "#26FFFFFF"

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
                        font.bold: true
                        color: root.colAccentDanger
                    }
                }

                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.clearUpNextQueue()
                    }
                }
            }

            // Close button
            Rectangle {
                width: 32
                height: 32
                radius: 16
                color: root.colBgCard
                border.color: root.colBorderShell

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 14
                    color: root.colTextSecondary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.close()
                }
            }
        }

        // Divider
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.colBorderInner
        }

        // Content container
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Empty state
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 320)
                visible: !player.upNextTracks || player.upNextTracks.length === 0
                spacing: 12

                ArgonIcon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "queue"
                    size: 54
                    color: root.colTextSubdued
                    opacity: 0.35
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Очередь пуста"
                    font.pixelSize: 16
                    font.bold: true
                    color: root.colTextPrimary
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    text: "Воспроизведение закончится после текущего трека."
                    font.pixelSize: 13
                    color: root.colTextSecondary
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                }
            }

            // List of upcoming tracks
            ListView {
                id: queueList
                anchors.fill: parent
                visible: player.upNextTracks && player.upNextTracks.length > 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 6
                model: player.upNextTracks

            delegate: Rectangle {
                id: itemRoot
                width: queueList.width
                height: 54
                radius: 12
                color: trackArea.pressed ? root.colBgHighlight : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10

                    // Track position number in queue
                    Text {
                        text: (index + 1)
                        font.pixelSize: 12
                        font.bold: true
                        font.family: "JetBrains Mono"
                        color: root.colTextSubdued
                        Layout.preferredWidth: 20
                        horizontalAlignment: Text.AlignHCenter
                    }

                    // Cover thumbnail
                    Rectangle {
                        Layout.preferredWidth: 38
                        Layout.preferredHeight: 38
                        radius: 8
                        color: root.colBgCard
                        border.color: root.colBorderShell
                        clip: true

                        Image {
                            id: thumbImg
                            anchors.fill: parent
                            source: modelData.coverUrl || ""
                            sourceSize: Qt.size(80, 80)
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

                    // Track info
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: modelData.title || "Трек"
                            font.pixelSize: 14
                            font.bold: true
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

                    // Track duration
                    Text {
                        text: modelData.duration || ""
                        font.pixelSize: 11
                        font.family: "JetBrains Mono"
                        color: root.colTextSubdued
                    }

                    // Remove button
                    Rectangle {
                        id: removeBtn
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                        radius: 16
                        color: removeArea.pressed ? "#33E05353" : (removeArea.containsMouse ? "#1AE05353" : "transparent")

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "close"
                            size: 14
                            color: removeArea.containsMouse || removeArea.pressed ? root.colAccentDanger : root.colTextSubdued
                        }

                        MouseArea {
                            id: removeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                player.triggerHaptic()
                                player.removeQueueTrack(modelData.queueIndex)
                            }
                        }
                    }
                }

                // MouseArea for whole track item (excluding remove button)
                MouseArea {
                    id: trackArea
                    anchors.fill: parent
                    anchors.rightMargin: 40 // don't overlap remove button
                    onClicked: {
                        player.triggerHaptic()
                        player.playQueueTrack(modelData.queueIndex)
                        root.close()
                    }
                }
            }
        }
    }
}

}
