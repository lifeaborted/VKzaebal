import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    x: 0
    y: 0
    transform: Translate {
        id: slideTransform
        x: root.isOpen ? 0 : (root.parent ? root.parent.width : 1000)
        Behavior on x {
            NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
        }
    }
    visible: root.isOpen || slideTransform.x < (root.parent ? root.parent.width : 1000)

    property bool isOpen: false
    property string title: ""
    property string subtitle: ""
    property string sortLabel: "По дате добавления"
    property string viewMode: "tracks" // "tracks" or "albums"
    property string previousViewMode: ""
    property var albumsList: []
    property var customTracksList: []

    function goBack() {
        if (root.previousViewMode !== "") {
            root.viewMode = root.previousViewMode
            root.previousViewMode = ""
        } else {
            root.isOpen = false
        }
    }

    signal backClicked()
    signal shuffleClicked()
    signal sortClicked()
    signal trackClicked(int index)
    signal likeClicked(int index, bool isLibrary)
    signal moreClicked(int index, string title, string artist, bool isLibrary)
    signal albumSelected(string albumTitle, string albumArtist, string albumSource, int albumIndex)

    readonly property color colBgBase: (typeof window !== "undefined" && window.colBgBase) ? window.colBgBase : "#0B0C10"
    readonly property color colBgSurfaceElevated: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#222530"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colAccentGreen: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#7C8290"

    Rectangle {
        anchors.fill: parent
        color: root.colBgBase
        MouseArea { anchors.fill: parent }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 12
        anchors.bottomMargin: 16
        spacing: 12

        // Top Bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Rectangle {
                width: 42
                height: 42
                radius: 14
                color: root.colBgSurfaceElevated
                border.color: root.colBorderShell

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "arrow-left"
                    size: 18
                    color: root.colTextPrimary
                }

                MouseArea {
                    anchors.centerIn: parent
                    width: 48
                    height: 48
                    onClicked: root.backClicked()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Text {
                    text: root.title
                    font.pixelSize: 20
                    font.bold: true
                    color: root.colTextPrimary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    text: root.subtitle
                    font.pixelSize: 12
                    color: root.colTextSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // Action Controls Pill Row (Перемешать + Сортировка)
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.viewMode === "tracks"

            // Кнопка: Перемешать (Primary)
            Rectangle {
                height: 38
                width: shuffleRow.implicitWidth + 26
                radius: 19
                color: root.colAccentGreen

                RowLayout {
                    id: shuffleRow
                    anchors.centerIn: parent
                    spacing: 6

                    ArgonIcon {
                        name: "shuffle"
                        size: 14
                        color: (typeof window !== "undefined" && window.contrastOn) ? window.contrastOn(root.colAccentGreen) : "#0B0C10"
                    }

                    Text {
                        text: "Перемешать"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: (typeof window !== "undefined" && window.contrastOn) ? window.contrastOn(root.colAccentGreen) : "#0B0C10"
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.topMargin: -5
                    anchors.bottomMargin: -5
                    onClicked: root.shuffleClicked()
                }
            }

            // Кнопка: Сортировка
            Rectangle {
                height: 38
                width: sortRow.implicitWidth + 26
                radius: 19
                color: root.colBgSurfaceElevated
                border.color: Qt.rgba(root.colAccentGreen.r, root.colAccentGreen.g, root.colAccentGreen.b, 0.32)

                RowLayout {
                    id: sortRow
                    anchors.centerIn: parent
                    spacing: 6

                    ArgonIcon {
                        name: "sort"
                        size: 14
                        color: root.colAccentGreen
                    }

                    Text {
                        text: root.sortLabel
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: root.colTextPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.topMargin: -5
                    anchors.bottomMargin: -5
                    onClicked: root.sortClicked()
                }
            }

            Item { Layout.fillWidth: true }
        }

        // Содержимое: Список треков
        ListView {
            id: trackListView
            visible: root.viewMode === "tracks"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            synchronousDrag: true
            maximumFlickVelocity: 8500
            flickDeceleration: 2100
            cacheBuffer: 960
            pressDelay: 45
            model: trackModel

            ScrollBar.vertical: ScrollBar { active: true }

            delegate: TrackDelegate {
                width: trackListView.width

                onTrackClicked: root.trackClicked(model.index)
                onLikeClicked: root.likeClicked(model.index, model.isLibrary)
                onMoreClicked: root.moreClicked(model.index, model.title || "Трек", model.artist || "", model.isLibrary)
            }

            footer: Item {
                width: trackListView.width
                height: (typeof window !== "undefined" ? window.bottomOverlayClearance : 164)
            }
        }

        // Содержимое: Сетка альбомов (для режима "Все альбомы")
        GridView {
            id: albumsGrid
            visible: root.viewMode === "albums"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            cellWidth: width / 2
            cellHeight: cellWidth + 40
            boundsBehavior: Flickable.StopAtBounds
            synchronousDrag: true
            maximumFlickVelocity: 8500
            flickDeceleration: 2100
            cacheBuffer: 960
            model: root.albumsList

            ScrollBar.vertical: ScrollBar { active: true }

            delegate: ColumnLayout {
                width: albumsGrid.cellWidth - 10
                spacing: 6

                Rectangle {
                    width: parent.width
                    height: width
                    radius: 12
                    color: modelData.color || "#181820"
                    border.color: root.colBorderShell
                    clip: true

                    Image {
                        id: gridAlbumCover
                        anchors.fill: parent
                        source: modelData.coverUrl || ""
                        sourceSize: Qt.size(256, 256)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        visible: source !== "" && status === Image.Ready
                    }

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "disc"
                        size: parent.width * 0.42
                        color: "#3A3A48"
                        visible: !gridAlbumCover.visible
                    }

                    SourceBadge {
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        anchors.margins: 6
                        sourceName: modelData.source || "VK"
                        badgeSize: 14
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.albumSelected(modelData.title || "", modelData.artist || modelData.subtitle || "", modelData.source || "", index)
                    }
                }

                Text {
                    text: modelData.title || ""
                    font.pixelSize: 13
                    font.bold: true
                    color: root.colTextPrimary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    text: modelData.subtitle || modelData.artist || ""
                    font.pixelSize: 11
                    color: root.colTextSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            footer: Item {
                width: albumsGrid.width
                height: (typeof window !== "undefined" ? window.bottomOverlayClearance : 164)
            }
        }
    }
}
