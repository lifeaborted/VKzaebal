import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    x: 0
    y: parent ? (parent.height - height) : 0
    width: parent ? parent.width : 360
    height: Math.min(568, parent ? parent.height * 0.85 : 568)
    padding: 0
    z: 1000
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property int trackIndex: -1
    property int recIndex: -1
    property string trackTitle: ""
    property string trackArtist: ""
    property string trackSource: ""
    property bool isLibrary: false
    readonly property bool effectiveIsLibrary: (trackIndex < 0 && recIndex < 0 && player) ? player.isCurrentFavorite : isLibrary

    signal playRequested(int index, int recIdx)
    signal favoriteToggled(int index, int recIdx, bool isLibrary)
    signal waveRequested(int index, int recIdx)
    signal downloadRequested(int index, int recIdx)
    signal queueToggled(int index, int recIdx)
    signal addToPlaylistRequested(int index, int recIdx)
    signal goToAlbumRequested(int index, int recIdx, string title, string artist, string source)

    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#222530"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colAccentGreen: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"

    background: Rectangle {
        color: root.colBgSurface
        radius: 20
        border.color: root.colBorderShell
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 200; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 200; easing.type: Easing.OutCubic }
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
        anchors.topMargin: 16
        anchors.bottomMargin: 24
        spacing: 6

        // Handle
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 36
            height: 4
            radius: 2
            color: "#26FFFFFF"
            Layout.bottomMargin: 4
        }

        // Инфо о треке в шапке попапа
        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            Layout.bottomMargin: 6
            spacing: 2

            Text {
                text: root.trackTitle !== "" ? root.trackTitle : "Трек"
                font.pixelSize: 15
                font.bold: true
                color: root.colTextPrimary
                Layout.fillWidth: true
                elide: Text.ElideRight
            }

            Text {
                text: root.trackArtist !== "" ? root.trackArtist : "Неизвестный исполнитель"
                font.pixelSize: 12
                color: root.colTextSecondary
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.colBorderInner
            Layout.bottomMargin: 4
        }

        // 1. Воспроизвести сейчас
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actPlayM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon { name: "play"; size: 16; color: root.colAccentGreen }
                Text { text: "Воспроизвести сейчас"; font.pixelSize: 13; color: root.colTextPrimary }
            }

            MouseArea {
                id: actPlayM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.playRequested(root.trackIndex, root.recIndex)
                }
            }
        }

        // 2. Лайк / Избранное
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actFavM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon {
                    name: root.effectiveIsLibrary ? "heart-fill" : "heart"
                    size: 16
                    color: root.effectiveIsLibrary ? root.colAccentGreen : root.colTextSecondary
                }
                Text {
                    text: root.effectiveIsLibrary ? "Удалить из «Избранное»" : "Добавить в «Избранное»"
                    font.pixelSize: 13
                    color: root.colTextPrimary
                }
            }

            MouseArea {
                id: actFavM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.favoriteToggled(root.trackIndex, root.recIndex, root.effectiveIsLibrary)
                }
            }
        }

        // 2.5. Волна по треку
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actWaveM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon { name: "radar"; size: 16; color: root.colAccentGreen }
                Text { text: "Запустить волну по треку"; font.pixelSize: 13; color: root.colTextPrimary }
            }

            MouseArea {
                id: actWaveM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.waveRequested(root.trackIndex, root.recIndex)
                }
            }
        }

        // 3. Скачать трек
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actDlM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon { name: "download"; size: 16; color: root.colTextSecondary }
                Text { text: "Скачать трек на устройство"; font.pixelSize: 13; color: root.colTextPrimary }
            }

            MouseArea {
                id: actDlM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.downloadRequested(root.trackIndex, root.recIndex)
                }
            }
        }

        // 4. Очередь
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actQueueM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon {
                    name: "queue"
                    size: 16
                    color: (root.trackIndex >= 0 && player.isTrackInQueue(root.trackIndex)) ? root.colAccentGreen : root.colTextSecondary
                }
                Text {
                    text: (root.trackIndex >= 0 && player.isTrackInQueue(root.trackIndex)) ? "Убрать из очереди" : "Добавить в очередь"
                    font.pixelSize: 13
                    color: root.colTextPrimary
                }
            }

            MouseArea {
                id: actQueueM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.queueToggled(root.trackIndex, root.recIndex)
                }
            }
        }

        // 5. Добавить в плейлист
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actPlM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon { name: "plus"; size: 16; color: root.colTextSecondary }
                Text { text: "Добавить в плейлист..."; font.pixelSize: 13; color: root.colTextPrimary }
            }

            MouseArea {
                id: actPlM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.addToPlaylistRequested(root.trackIndex, root.recIndex)
                }
            }
        }

        // 6. Перейти к альбому релиза
        Rectangle {
            Layout.fillWidth: true
            height: 44
            radius: 8
            color: actAlbM.pressed ? root.colBgHighlight : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                spacing: 12
                ArgonIcon { name: "disc"; size: 16; color: root.colTextSecondary }
                Text { text: "Перейти к альбому релиза"; font.pixelSize: 13; color: root.colTextPrimary }
            }

            MouseArea {
                id: actAlbM
                anchors.fill: parent
                onClicked: {
                    root.close()
                    root.goToAlbumRequested(root.trackIndex, root.recIndex, root.trackTitle, root.trackArtist, root.trackSource)
                }
            }
        }

        // 7. Отмена
        Rectangle {
            Layout.fillWidth: true
            height: 42
            radius: 8
            color: "#0DFFFFFF"

            Text {
                anchors.centerIn: parent
                text: "Отмена"
                font.pixelSize: 13
                font.bold: true
                color: root.colTextSecondary
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.close()
            }
        }
    }
}
