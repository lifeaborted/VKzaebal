import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    width: parent ? parent.width : 360
    height: 62
    radius: 12

    readonly property var itemData: (typeof modelData !== "undefined" && modelData !== null) ? modelData : model
    readonly property color colAccent: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#7C8290"
    readonly property color colSurface: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBorder: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colDivider: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colActiveBg: (typeof window !== "undefined" && window.colAccentActiveHl) ? window.colAccentActiveHl : "#1447B881"

    color: (itemData && itemData.isPlaying)
           ? root.colActiveBg
           : (itemMouse.pressed ? Qt.rgba(1, 1, 1, 0.05) : "transparent")

    Behavior on color {
        ColorAnimation { duration: 120 }
    }

    signal trackClicked()
    signal likeClicked()
    signal moreClicked()

    // Основная зона нажатия по треку (не перекрывает Лайк и Меню справа)
    MouseArea {
        id: itemMouse
        anchors.fill: parent
        anchors.rightMargin: 96
        onClicked: root.trackClicked()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 0
        spacing: 12
        z: 2

        // Обложка трека 46x46 с бейджем источника
        Rectangle {
            Layout.preferredWidth: 46
            Layout.preferredHeight: 46
            radius: 9
            color: root.colSurface
            border.color: root.colBorder
            border.width: 1
            clip: true

            Image {
                id: trackThumb
                anchors.fill: parent
                source: (root.itemData && (root.itemData.thumbnailUrl || root.itemData.coverUrl)) || ""
                sourceSize: Qt.size(120, 120)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: source !== "" && status === Image.Ready
            }

            ArgonIcon {
                anchors.centerIn: parent
                visible: !trackThumb.visible
                name: "disc"
                size: 20
                color: "#3E4350"
            }

            SourceBadge {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.margins: 2
                sourceName: (root.itemData && root.itemData.source) || "VK"
                badgeSize: 11
            }
        }

        // Название и исполнитель
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Text {
                text: (root.itemData && root.itemData.title) || "Без названия"
                font.pixelSize: 14
                font.weight: (root.itemData && root.itemData.isPlaying) ? Font.DemiBold : Font.Medium
                color: (root.itemData && root.itemData.isPlaying) ? root.colAccent : root.colTextPrimary
                Layout.fillWidth: true
                elide: Text.ElideRight
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: (root.itemData && root.itemData.artist) !== "" ? root.itemData.artist : "Неизвестный исполнитель"
                    font.pixelSize: 12
                    color: root.colTextSecondary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: (root.itemData && root.itemData.durationStr) || ""
                    font.pixelSize: 11
                    color: root.colTextSubdued
                    visible: text !== ""
                    font.features: ({ "tnum": 1 })
                }
            }
        }

        // Кнопки Лайк и Меню (строго 48x48 зоны касания)
        RowLayout {
            Layout.preferredWidth: 96
            Layout.preferredHeight: 48
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            spacing: 0

            Item {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48

                ArgonIcon {
                    anchors.centerIn: parent
                    name: (root.itemData && root.itemData.isLibrary) ? "heart-fill" : "heart"
                    size: 17
                    color: (root.itemData && root.itemData.isLibrary) ? root.colAccent : root.colTextSubdued
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.likeClicked()
                }
            }

            Item {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "more"
                    size: 17
                    color: root.colTextSecondary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.moreClicked()
                }
            }
        }
    }

    // Тонкий разделитель в стиле Apple Music / Obsidian Glass
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.leftMargin: 62
        anchors.right: parent.right
        anchors.rightMargin: 8
        height: 1
        color: root.colDivider
    }
}
