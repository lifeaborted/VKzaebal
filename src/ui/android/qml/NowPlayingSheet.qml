import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    y: 0
    width: parent.width
    height: parent.height
    padding: 0
    modal: true
    focus: true
    z: 100
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property color colBgBase: (typeof window !== "undefined" && window.colBgBase) ? window.colBgBase : "#09090C"
    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurface) ? window.colBgSurface : "#111116"
    readonly property color colBgSurfaceElevated: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#16161D"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#1AFFFFFF"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#FFFFFF"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"

    background: Rectangle {
        color: root.colBgBase

        // Тонкий мягкий градиент сверху
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 280
            gradient: Gradient {
                GradientStop { position: 0.0; color: root.colBgSurfaceElevated }
                GradientStop { position: 1.0; color: root.colBgBase }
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

    signal openEqualizer()
    signal openMoreActions()
    signal openArtistSearch(string artist)

    readonly property color accentColor: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : ((typeof player !== "undefined" && player && player.themeAccentColor) ? Qt.color(player.themeAccentColor) : "#47B881")
    readonly property color accentColorDim: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.15)

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 12
        anchors.bottomMargin: 24
        spacing: 12

        // Верхний бар с кнопкой свернуть, заголовком и кнопкой опций
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4

            Rectangle {
                width: 36
                height: 36
                radius: 18
                color: root.colBgSurfaceElevated
                border.color: root.colBorderShell

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "chevron-down"
                    size: 16
                    color: root.colTextSecondary
                }

                MouseArea {
                    anchors.centerIn: parent
                    width: 48
                    height: 48
                    onClicked: root.close()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Text {
                    text: "СЕЙЧАС ИГРАЕТ"
                    font.pixelSize: 10
                    font.bold: true
                    color: "#5C5C66"
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                }

                Text {
                    text: player.currentTrackSource
                    font.pixelSize: 12
                    font.bold: true
                    color: "#9E9EA8"
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                width: 38
                height: 38
                radius: 19
                color: "#16161D"
                border.color: "#1AFFFFFF"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "more"
                    size: 16
                    color: "#9E9EA8"
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -10
                    onClicked: root.openMoreActions()
                }
            }
        }

        Item { Layout.fillHeight: true; Layout.preferredHeight: 6 }

        // Большая обложка альбома с скруглением
        Rectangle {
            id: coverContainer
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(root.width - 64, 310)
            Layout.preferredHeight: Layout.preferredWidth
            radius: 16
            color: "#16161D"
            border.color: "#14FFFFFF"
            clip: true

            Image {
                id: coverImg
                anchors.fill: parent
                source: player.currentCoverUrl
                sourceSize: Qt.size(600, 600)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: player.currentCoverUrl !== "" && status === Image.Ready
            }

            // Плейсхолдер винила если нет обложки
            Item {
                anchors.centerIn: parent
                visible: !coverImg.visible
                width: 80
                height: 80

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "disc"
                    size: 72
                    color: "#2C2C35"
                }
            }

            // Микро-бейдж источника в углу обложки
            SourceBadge {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.margins: 10
                sourceName: player.currentTrackSource
                badgeSize: 16
            }
        }

        Item { Layout.fillHeight: true; Layout.preferredHeight: 6 }

        // Строка: Название трека + Артист + Лайк
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    text: player.currentTitle
                    font.pixelSize: 18
                    font.bold: true
                    color: "#FFFFFF"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: player.currentArtist !== "" ? player.currentArtist : "Неизвестный исполнитель"
                    font.pixelSize: 14
                    color: "#9E9EA8"
                    Layout.fillWidth: true
                    elide: Text.ElideRight

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (player.currentArtist !== "") {
                                root.openArtistSearch(player.currentArtist)
                            }
                        }
                    }
                }
            }

            // Кнопка лайка (heart / heart-fill)
            Rectangle {
                width: 40
                height: 40
                radius: 20
                color: player.isCurrentFavorite ? root.accentColorDim : "#16161D"
                border.color: player.isCurrentFavorite ? root.accentColor : "#1AFFFFFF"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: player.isCurrentFavorite ? "heart-fill" : "heart"
                    size: 18
                    color: player.isCurrentFavorite ? root.accentColor : "#9E9EA8"
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    onClicked: {
                        player.triggerHaptic()
                        player.toggleCurrentFavorite()
                    }
                }
            }
        }

        // Ползунок перемотки (SeekBar)
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            function formatTime(ms) {
                var totalSec = Math.floor(Math.max(0, ms) / 1000)
                var m = Math.floor(totalSec / 60)
                var s = totalSec % 60
                return m + ":" + (s < 10 ? "0" : "") + s
            }

            Slider {
                id: seekSlider
                Layout.fillWidth: true
                from: 0
                to: Math.max(1, player.durationMs)
                value: pressed ? value : player.positionMs

                onPressedChanged: {
                    if (!pressed) {
                        player.triggerHaptic()
                        player.seek(value)
                    }
                }

                background: Rectangle {
                    x: seekSlider.leftPadding
                    y: seekSlider.topPadding + seekSlider.availableHeight / 2 - 2
                    width: seekSlider.availableWidth
                    height: 4
                    radius: 2
                    color: "#1F1F28"

                    Rectangle {
                        width: seekSlider.visualPosition * parent.width
                        height: parent.height
                        color: root.accentColor
                        radius: 2
                    }
                }

                handle: Rectangle {
                    x: seekSlider.leftPadding + seekSlider.visualPosition * (seekSlider.availableWidth - width)
                    y: seekSlider.topPadding + seekSlider.availableHeight / 2 - height / 2
                    width: seekSlider.pressed ? 14 : 10
                    height: width
                    radius: width / 2
                    color: "#FFFFFF"
                }
            }

            RowLayout {
                Layout.fillWidth: true

                Text {
                    text: seekSlider.pressed ? parent.formatTime(seekSlider.value) : player.formattedPosition
                    font.pixelSize: 11
                    font.family: "JetBrains Mono"
                    color: "#5C5C66"
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: player.formattedDuration
                    font.pixelSize: 11
                    font.family: "JetBrains Mono"
                    color: "#5C5C66"
                }
            }
        }

        // Кнопки управления воспроизведением (Shuffle, Prev, Play/Pause, Next, Repeat)
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 20
            Layout.topMargin: 4
            Layout.bottomMargin: 4

            // Шафл
            Rectangle {
                width: 38
                height: 38
                radius: 19
                color: player.isShuffle ? root.accentColorDim : "transparent"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "shuffle"
                    size: 18
                    color: player.isShuffle ? root.accentColor : "#5C5C66"
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.setShuffle(!player.isShuffle)
                    }
                }
            }

            // Предыдущий трек
            Rectangle {
                width: 44
                height: 44
                radius: 22
                color: "transparent"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "prev"
                    size: 22
                    color: "#FFFFFF"
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.prevTrack()
                    }
                }
            }

            // Play / Pause (крупная круглая кнопка со студийным акцентом)
            Rectangle {
                width: 62
                height: 62
                radius: 31
                color: root.accentColor

                ArgonIcon {
                    anchors.centerIn: parent
                    name: player.isPlaying ? "pause" : "play"
                    size: 24
                    color: "#09090C"
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.togglePlay()
                    }
                }
            }

            // Следующий трек
            Rectangle {
                width: 44
                height: 44
                radius: 22
                color: "transparent"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "next"
                    size: 22
                    color: "#FFFFFF"
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.nextTrack()
                    }
                }
            }

            // Повтор
            Rectangle {
                width: 38
                height: 38
                radius: 19
                color: player.repeatMode !== 0 ? root.accentColorDim : "transparent"

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "repeat"
                    size: 18
                    color: player.repeatMode !== 0 ? root.accentColor : "#5C5C66"
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.toggleRepeat()
                    }
                }
            }
        }

        // Нижняя панель действий (Текст песни + Очередь воспроизведения)
        RowLayout {
            Layout.fillWidth: true
            height: 48
            spacing: 10
            Layout.topMargin: 12
            Layout.bottomMargin: 8

            // Кнопка: Текст песни (Lyrics)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 14
                color: lyricsMouse.pressed ? "#1F1F28" : "#16161D"
                border.color: "#14FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8

                    ArgonIcon {
                        name: "lyrics"
                        size: 16
                        color: root.accentColor
                    }

                    Text {
                        text: "Текст"
                        font.pixelSize: 13
                        font.bold: true
                        color: "#FFFFFF"
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        text: player.currentLyrics !== "" ? "[ТЕКСТ]" : "[ОТКРЫТЬ]"
                        font.pixelSize: 10
                        font.family: "JetBrains Mono"
                        font.bold: true
                        color: root.accentColor
                    }
                }

                MouseArea {
                    id: lyricsMouse
                    anchors.fill: parent
                    onClicked: {
                        lyricsPopup.open()
                        if (player.currentLyrics === "") {
                            player.fetchLyrics()
                        }
                    }
                }
            }

            // Кнопка: Очередь треков (Up Next Queue)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 14
                color: queueMouse.pressed ? "#1F1F28" : "#16161D"
                border.color: "#14FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8

                    ArgonIcon {
                        name: "queue"
                        size: 16
                        color: root.accentColor
                    }

                    Text {
                        text: "Очередь"
                        font.pixelSize: 13
                        font.bold: true
                        color: "#FFFFFF"
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        text: (player.upNextTracks && player.upNextTracks.length > 0)
                              ? ("+" + player.upNextTracks.length)
                              : "[ПУСТО]"
                        font.pixelSize: 10
                        font.family: "JetBrains Mono"
                        font.bold: true
                        color: (player.upNextTracks && player.upNextTracks.length > 0) ? root.accentColor : "#5C5C66"
                    }
                }

                MouseArea {
                    id: queueMouse
                    anchors.fill: parent
                    onClicked: {
                        player.refreshQueue()
                        queueSheet.open()
                    }
                }
            }
        }
    }

    // =========================================================================
    // Всплывающее окно текста песни (Lyrics Sheet)
    // =========================================================================
    Popup {
        id: lyricsPopup
        width: parent.width
        height: Math.min(parent.height * 0.82, 600)
        y: parent.height - height
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            color: root.colBgSurface
            radius: 20
            border.color: root.colBorderShell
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

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true

                Text {
                    text: "Текст песни"
                    font.pixelSize: 18
                    font.bold: true
                    color: root.colTextPrimary
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 32
                    height: 32
                    radius: 16
                    color: root.colBgSurfaceElevated
                    border.color: root.colBorderShell

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 14
                        color: root.colTextSecondary
                    }

                    MouseArea {
                        anchors.centerIn: parent
                        width: 48
                        height: 48
                        onClicked: lyricsPopup.close()
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: player.currentTitle
                    font.pixelSize: 14
                    font.bold: true
                    color: "#FFFFFF"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: player.currentArtist
                    font.pixelSize: 12
                    color: "#9E9EA8"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: "#14FFFFFF"
            }

            Flickable {
                id: lyricsFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: lyricsText.implicitHeight + 40
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Text {
                    id: lyricsText
                    width: lyricsFlick.width
                    text: player.currentLyrics !== "" ? player.currentLyrics : "Текст загружается или не найден..."
                    font.pixelSize: 15
                    lineHeight: 1.5
                    color: player.currentLyrics !== "" ? "#FFFFFF" : "#5C5C66"
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }

    // =========================================================================
    // Всплывающее окно очереди воспроизведения (Queue Sheet)
    // =========================================================================
    QueueSheet {
        id: queueSheet
    }
}
