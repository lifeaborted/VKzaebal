import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    signal authRequested(string service)

    function wcagContrastText(c) {
        var col = Qt.color(c)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        var lum = 0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)
        return lum > 0.1855 ? "#09090C" : "#FFFFFF"
    }

    readonly property var services: [
        { id: "VK", label: "VKontakte", color: "#2787F5" },
        { id: "Yandex", label: "Яндекс Музыка", color: "#FFCC00" },
        { id: "SoundCloud", label: "SoundCloud", color: "#FF5500" },
        { id: "YouTube", label: "YouTube Music", color: "#FF3333" },
        { id: "Spotify", label: "Spotify", color: "#1DB954" }
    ]

    property string selectedService: "VK"

    readonly property color selectedColor: {
        for (var i = 0; i < services.length; ++i) {
            if (services[i].id === selectedService) {
                return Qt.color(services[i].color)
            }
        }
        return (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : Qt.color("#47B881")
    }

    // Блокировка прокликивания основного интерфейса под экраном онбординга
    MouseArea {
        anchors.fill: parent
        onClicked: {}
    }

    // Фоновая подложка (Argon Dark Base)
    Rectangle {
        id: bgBase
        anchors.fill: parent
        color: (typeof window !== "undefined" && window.colBgBase) ? window.colBgBase : "#0C0C10"

        // Мягкое радиальное фоновое свечение под выбранный сервис
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: -40
            width: parent.width * 1.2
            height: 280
            radius: width / 2
            opacity: 0.10
            color: root.selectedColor

            Behavior on color {
                ColorAnimation { duration: 350; easing.type: Easing.OutCubic }
            }
        }
    }

    Flickable {
        id: mainFlickable
        anchors.fill: parent
        contentWidth: parent.width
        contentHeight: Math.max(parent.height, contentCol.implicitHeight + 60)
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: contentCol
            width: Math.min(parent.width - 32, 380)
            anchors.centerIn: parent
            spacing: 20

            // 1. Артворк / Иконка приложения с акцентным свечением
            Item {
                Layout.alignment: Qt.AlignHCenter
                width: 76
                height: 76

                Rectangle {
                    anchors.fill: parent
                    radius: 24
                    color: "#16161D"
                    border.color: "#2A2A38"
                    border.width: 1

                    Rectangle {
                        anchors.centerIn: parent
                        width: 56
                        height: 56
                        radius: 28
                        color: root.selectedColor
                        opacity: 0.16

                        Behavior on color {
                            ColorAnimation { duration: 250 }
                        }
                    }

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "music"
                        size: 34
                        color: root.selectedColor

                        Behavior on color {
                            ColorAnimation { duration: 250 }
                        }
                    }
                }
            }

            // 2. Главный заголовок
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Добро пожаловать"
                font.pixelSize: 24
                font.bold: true
                color: "#FFFFFF"
            }

            // 3. Подзаголовок
            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                text: "Выберите ваш музыкальный сервис для синхронизации плейлистов или продолжите без авторизации."
                font.pixelSize: 13
                lineHeight: 1.3
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                color: "#8E8E9F"
            }

            Item { height: 6 }

            // 4. Список источников (Flow с авто-переносом)
            Flow {
                id: sourcesFlow
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                spacing: 10

                Repeater {
                    model: root.services
                    delegate: Rectangle {
                        id: tile
                        readonly property bool isSelected: root.selectedService === modelData.id
                        readonly property color itemColor: Qt.color(modelData.color)

                        height: 42
                        width: tileRow.implicitWidth + 24
                        radius: 12
                        color: isSelected ? Qt.rgba(itemColor.r, itemColor.g, itemColor.b, 0.18) : "#14141B"
                        border.color: isSelected ? itemColor : "#22222E"
                        border.width: isSelected ? 1.5 : 1

                        Behavior on color { ColorAnimation { duration: 200 } }
                        Behavior on border.color { ColorAnimation { duration: 200 } }

                        scale: tileMouseArea.pressed ? 0.95 : (isSelected ? 1.02 : 1.0)
                        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }

                        Row {
                            id: tileRow
                            anchors.centerIn: parent
                            spacing: 8

                            SourceBadge {
                                anchors.verticalCenter: parent.verticalCenter
                                sourceName: modelData.id
                                badgeSize: 16
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                font.pixelSize: 13
                                font.bold: tile.isSelected
                                color: tile.isSelected ? "#FFFFFF" : "#8E8E9F"

                                Behavior on color { ColorAnimation { duration: 150 } }
                            }
                        }

                        MouseArea {
                            id: tileMouseArea
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.selectedService = modelData.id
                                if (player) player.triggerHaptic()
                            }
                        }
                    }
                }
            }

            Item { height: 10 }

            // 5. Кнопка "Войти"
            Rectangle {
                id: enterButton
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: 280
                height: 48
                radius: 14
                color: root.selectedColor
                border.color: Qt.lighter(root.selectedColor, 1.15)
                border.width: 1

                Behavior on color {
                    ColorAnimation { duration: 250; easing.type: Easing.OutCubic }
                }

                scale: enterMouseArea.pressed ? 0.97 : 1.0
                Behavior on scale { NumberAnimation { duration: 100 } }

                Text {
                    anchors.centerIn: parent
                    text: "Войти"
                    font.pixelSize: 16
                    font.bold: true
                    color: root.wcagContrastText(root.selectedColor)
                }

                MouseArea {
                    id: enterMouseArea
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        var svc = root.selectedService
                        if (player) {
                            player.triggerHaptic()
                            player.completeOnboarding()
                        }
                        root.authRequested(svc)
                        if (typeof authDialog !== "undefined" && authDialog) {
                            authDialog.openForService(svc)
                        }
                    }
                }
            }

            // 6. Кнопка "Пропустить и слушать без аккаунта"
            Rectangle {
                id: skipButton
                Layout.alignment: Qt.AlignHCenter
                height: 38
                implicitWidth: skipText.implicitWidth + 28
                radius: 19
                color: skipMouseArea.pressed ? "#1FFFFFFF" : "transparent"

                Behavior on color { ColorAnimation { duration: 150 } }

                Text {
                    id: skipText
                    anchors.centerIn: parent
                    text: "Пропустить и слушать без аккаунта"
                    font.pixelSize: 13
                    color: skipMouseArea.pressed ? "#FFFFFF" : "#7A7A8C"
                }

                MouseArea {
                    id: skipMouseArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (player) {
                            player.triggerHaptic()
                            player.completeOnboarding()
                        }
                    }
                }
            }
        }
    }
}
