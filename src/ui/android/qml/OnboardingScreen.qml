import QtQuick
import QtQuick.Controls

Item {
    id: root

    signal authRequested(string service)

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

    // -------------------------------------------------------------------------
    // ФОН И АМБИЕНТНОЕ СВЕЧЕНИЕ (Argon Dark Theme)
    // -------------------------------------------------------------------------
    Rectangle {
        id: bgBase
        anchors.fill: parent
        color: (typeof window !== "undefined" && window.colBgBase) ? window.colBgBase : "#0C0C10"

        // Верхний мягкий градиентный ореол под выбранный сервис
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: -70
            width: 320
            height: 320
            radius: 160
            opacity: 0.12
            color: root.selectedColor

            Behavior on color {
                ColorAnimation { duration: 350; easing.type: Easing.OutCubic }
            }
        }

        // Нижнее легкое свечение
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: -60
            width: 260
            height: 260
            radius: 130
            opacity: 0.05
            color: root.selectedColor

            Behavior on color {
                ColorAnimation { duration: 350; easing.type: Easing.OutCubic }
            }
        }
    }

    // -------------------------------------------------------------------------
    // ВЕРХНЯЯ ЧАСТЬ (Логотип, Заголовки, Плитки сервисов Flow)
    // Расположена над строго центрированной кнопкой "Войти"
    // -------------------------------------------------------------------------
    Item {
        id: topSection
        anchors.top: parent.top
        anchors.bottom: enterButton.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: Math.max(16, parent.height * 0.04)
        anchors.bottomMargin: 16

        Flickable {
            id: topFlickable
            anchors.fill: parent
            contentWidth: parent.width
            contentHeight: topContentColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AlwaysOff }
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AlwaysOff }

            Column {
                id: topContentColumn
                width: parent.width
                y: Math.max(0, (topSection.height - implicitHeight) / 2)
                spacing: 16

                // 1. Артворк / Иконка приложения
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 70
                    height: 70

                    Rectangle {
                        anchors.fill: parent
                        radius: 22
                        color: "#16161D"
                        border.color: "#2A2A38"
                        border.width: 1

                        Rectangle {
                            anchors.centerIn: parent
                            width: 52
                            height: 52
                            radius: 26
                            color: root.selectedColor
                            opacity: 0.15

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
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Добро пожаловать"
                    font.pixelSize: 24
                    font.bold: true
                    color: "#FFFFFF"
                }

                // 3. Подзаголовок
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width - 48, 340)
                    text: "Выберите ваш музыкальный сервис для синхронизации плейлистов или продолжите без авторизации."
                    font.pixelSize: 13
                    lineHeight: 1.3
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    color: "#8E8E9F"
                }

                Item {
                    width: parent.width
                    height: 4
                }

                // 4. Список источников: auto-wrapping Flow
                Flow {
                    id: sourcesFlow
                    spacing: 10
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width - 32, 360)

                    Repeater {
                        model: root.services
                        delegate: Rectangle {
                            id: tile
                            readonly property bool isSelected: root.selectedService === modelData.id
                            readonly property color itemColor: Qt.color(modelData.color)

                            height: 38
                            width: tileRow.implicitWidth + 24
                            radius: 12
                            color: isSelected ? Qt.rgba(itemColor.r, itemColor.g, itemColor.b, 0.16) : "#14141B"
                            border.color: isSelected ? itemColor : "#22222E"
                            border.width: isSelected ? 1.5 : 1

                            Behavior on color {
                                ColorAnimation { duration: 200 }
                            }
                            Behavior on border.color {
                                ColorAnimation { duration: 200 }
                            }

                            scale: tileMouseArea.pressed ? 0.95 : (isSelected ? 1.02 : 1.0)
                            Behavior on scale {
                                NumberAnimation { duration: 120; easing.type: Easing.OutQuad }
                            }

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

                                    Behavior on color {
                                        ColorAnimation { duration: 150 }
                                    }
                                }
                            }

                            MouseArea {
                                id: tileMouseArea
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.selectedService = modelData.id
                                    if (player) {
                                        player.triggerHaptic()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // КНОПКА "ВОЙТИ" (Строго фиксирована по центру экрана: X и Y)
    // -------------------------------------------------------------------------
    Rectangle {
        id: enterButton
        anchors.centerIn: parent
        width: 220
        height: 48
        radius: 14
        color: root.selectedColor
        border.color: Qt.lighter(root.selectedColor, 1.2)
        border.width: 1

        Behavior on color {
            ColorAnimation { duration: 250; easing.type: Easing.OutCubic }
        }

        scale: enterMouseArea.pressed ? 0.96 : 1.0
        Behavior on scale {
            NumberAnimation { duration: 100 }
        }

        Text {
            anchors.centerIn: parent
            text: "Войти"
            font.pixelSize: 16
            font.bold: true
            color: root.selectedService === "Yandex" ? "#121218" : "#FFFFFF"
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

    // -------------------------------------------------------------------------
    // КНОПКА "ПРОПУСТИТЬ" (Внизу экрана)
    // -------------------------------------------------------------------------
    Rectangle {
        id: skipButton
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 40
        anchors.horizontalCenter: parent.horizontalCenter
        width: skipText.implicitWidth + 32
        height: 40
        radius: 20
        color: skipMouseArea.pressed ? "#1FFFFFFF" : (skipMouseArea.containsMouse ? "#0DFFFFFF" : "transparent")

        Behavior on color {
            ColorAnimation { duration: 150 }
        }

        Text {
            id: skipText
            anchors.centerIn: parent
            text: "Пропустить и слушать без аккаунта"
            font.pixelSize: 13
            font.bold: false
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
