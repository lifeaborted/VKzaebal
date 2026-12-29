import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Popup {
    id: root
    y: 0
    width: parent ? parent.width : 400
    height: parent ? parent.height : 800
    padding: 0
    modal: true
    focus: true
    z: 100
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property color colBgBase: (typeof window !== "undefined" && window.colBgBase) ? window.colBgBase : "#0B0C10"
    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurface) ? window.colBgSurface : "#111319"
    readonly property color colBgSurfaceElevated: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colGlass: (typeof window !== "undefined" && window.colGlass) ? window.colGlass : "#D1181A22"
    readonly property color colGlassStrong: (typeof window !== "undefined" && window.colGlassStrong) ? window.colGlassStrong : "#F0181A22"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderGlass: (typeof window !== "undefined" && window.colBorderGlass) ? window.colBorderGlass : "#24FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"
    readonly property color colTextSubdued: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#7C8290"
    readonly property bool ambientEnabled: (typeof window !== "undefined") ? window.isAmbientGlowEnabled : true

    readonly property color accentColor: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : ((typeof player !== "undefined" && player && player.themeAccentColor) ? Qt.color(player.themeAccentColor) : "#47B881")
    readonly property color accentColorDim: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, 0.16)

    function sourceLabel(src) {
        if (!src) return ""
        var s = src.toUpperCase()
        if (s === "VK") return "ВКонтакте"
        if (s === "SOUNDCLOUD") return "SoundCloud"
        if (s === "YANDEX") return "Яндекс Музыка"
        if (s === "YOUTUBE") return "YouTube Music"
        if (s === "SPOTIFY") return "Spotify"
        if (s === "OFFLINE") return "Скачанные"
        return src
    }

    signal openEqualizer()
    signal openMoreActions()
    signal openArtistSearch(string artist)

    background: Rectangle {
        color: root.colBgBase
        clip: true

        // Размытая подложка текущей обложки (статичная, не анимируется)
        Item {
            anchors.fill: parent
            visible: root.ambientEnabled && npBgSource.status === Image.Ready

            Image {
                id: npBgSource
                anchors.fill: parent
                source: player.currentCoverUrl
                sourceSize: Qt.size(96, 96)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: false
            }

            MultiEffect {
                anchors.fill: parent
                anchors.margins: -36
                source: npBgSource
                blurEnabled: true
                blur: 1.0
                blurMax: 64
                saturation: 0.35
                opacity: 0.48
            }
        }

        // Тёмный градиент для читаемости текста (WCAG >= 4.5:1)
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(root.colBgBase.r, root.colBgBase.g, root.colBgBase.b, 0.48) }
                GradientStop { position: 0.45; color: Qt.rgba(root.colBgBase.r, root.colBgBase.g, root.colBgBase.b, 0.72) }
                GradientStop { position: 1.0; color: Qt.rgba(root.colBgBase.r, root.colBgBase.g, root.colBgBase.b, 0.94) }
            }
        }
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 240; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 240; easing.type: Easing.OutCubic }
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
        anchors.leftMargin: 22
        anchors.rightMargin: 22
        anchors.topMargin: 12
        anchors.bottomMargin: 22
        spacing: 12

        // Верхняя панель: боковые кнопки-иконки без подписей в духе Tactile Hi-Fi
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            // Слева: свернуть плеер
            Rectangle {
                Layout.preferredWidth: 42
                Layout.preferredHeight: 42
                radius: 14
                color: closeMouse.pressed ? Qt.rgba(1, 1, 1, 0.14) : root.colGlass
                border.color: root.colBorderGlass
                border.width: 1

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "chevron-down"
                    size: 18
                    color: root.colTextPrimary
                }

                MouseArea {
                    id: closeMouse
                    anchors.centerIn: parent
                    width: 48
                    height: 48
                    onClicked: root.close()
                }
            }

            // По центру: сдержанное название источника
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: root.sourceLabel(player.currentTrackSource) !== "" ? root.sourceLabel(player.currentTrackSource) : "Сейчас играет"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: root.accentColor
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            // Справа: меню действий (только иконка)
            Rectangle {
                Layout.preferredWidth: 42
                Layout.preferredHeight: 42
                radius: 14
                color: moreMouse.pressed ? Qt.rgba(1, 1, 1, 0.14) : root.colGlass
                border.color: root.colBorderGlass
                border.width: 1

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "more"
                    size: 18
                    color: root.colTextPrimary
                }

                MouseArea {
                    id: moreMouse
                    anchors.centerIn: parent
                    width: 48
                    height: 48
                    onClicked: root.openMoreActions()
                }
            }
        }

        Item { Layout.fillHeight: true; Layout.minimumHeight: 4 }

        // Постоянная квадратная обложка (не заменяется текстом/очередью/EQ)
        Item {
            id: coverContainer
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(root.width - 48, 336)
            Layout.preferredHeight: Layout.preferredWidth

            Rectangle {
                anchors.fill: parent
                radius: 20
                color: root.colBgSurfaceElevated
            }

            Image {
                id: coverImg
                anchors.fill: parent
                source: player.currentCoverUrl
                sourceSize: Qt.size(640, 640)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: false
            }

            Item {
                id: coverRoundMask
                anchors.fill: parent
                visible: false
                layer.enabled: true
                layer.smooth: true

                Rectangle {
                    anchors.fill: parent
                    radius: 20
                    color: "#FFFFFF"
                }
            }

            MultiEffect {
                anchors.fill: parent
                source: coverImg
                maskEnabled: true
                maskSource: coverRoundMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
                visible: player.currentCoverUrl !== "" && coverImg.status === Image.Ready
            }

            ArgonIcon {
                anchors.centerIn: parent
                visible: !(player.currentCoverUrl !== "" && coverImg.status === Image.Ready)
                name: "disc"
                size: 76
                color: "#383D4A"
            }

            Rectangle {
                anchors.fill: parent
                radius: 20
                color: "transparent"
                border.color: root.colBorderGlass
                border.width: 1
                z: 4
            }

            SourceBadge {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.margins: 12
                sourceName: player.currentTrackSource
                badgeSize: 16
                z: 5
            }
        }

        Item { Layout.fillHeight: true; Layout.minimumHeight: 4 }

        // Название трека, исполнитель и кнопка «Избранное»
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    text: player.currentTitle
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    color: root.colTextPrimary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Text {
                    text: player.currentArtist !== "" ? player.currentArtist : "Неизвестный исполнитель"
                    font.pixelSize: 15
                    color: root.colTextSecondary
                    Layout.fillWidth: true
                    elide: Text.ElideRight

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -6
                        onClicked: {
                            if (player.currentArtist !== "") {
                                root.openArtistSearch(player.currentArtist)
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                radius: 22
                color: player.isCurrentFavorite ? root.accentColorDim : root.colGlass
                border.color: player.isCurrentFavorite ? root.accentColor : root.colBorderGlass
                border.width: 1

                ArgonIcon {
                    anchors.centerIn: parent
                    name: player.isCurrentFavorite ? "heart-fill" : "heart"
                    size: 19
                    color: player.isCurrentFavorite ? root.accentColor : root.colTextSecondary
                }

                MouseArea {
                    anchors.centerIn: parent
                    width: 48
                    height: 48
                    onClicked: {
                        player.triggerHaptic()
                        player.toggleCurrentFavorite()
                    }
                }
            }
        }

        // Ползунок перемотки
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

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
                    color: "#2EFFFFFF"

                    Rectangle {
                        anchors.fill: parent
                        color: root.accentColor
                        radius: 2

                        transform: Scale {
                            origin.x: 0
                            xScale: Math.max(0.0, Math.min(1.0, seekSlider.visualPosition))
                        }
                    }
                }

                handle: Rectangle {
                    x: seekSlider.leftPadding + seekSlider.visualPosition * (seekSlider.availableWidth - width)
                    y: seekSlider.topPadding + seekSlider.availableHeight / 2 - height / 2
                    width: 16
                    height: 16
                    radius: 8
                    color: root.colTextPrimary
                    border.color: root.accentColor
                    border.width: 2.5
                    scale: seekSlider.pressed ? 1.2 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true

                Text {
                    text: seekSlider.pressed ? parent.formatTime(seekSlider.value) : player.formattedPosition
                    font.pixelSize: 11
                    color: root.colTextSecondary
                    font.features: ({ "tnum": 1 })
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: player.formattedDuration
                    font.pixelSize: 11
                    color: root.colTextSecondary
                    font.features: ({ "tnum": 1 })
                }
            }
        }

        // Основные кнопки управления (Shuffle, Prev, Play/Pause жемчужно-белый, Next, Repeat)
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            Layout.bottomMargin: 4
            spacing: 0

            // Shuffle
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 48

                Rectangle {
                    anchors.centerIn: parent
                    width: 40
                    height: 40
                    radius: 20
                    color: player.isShuffle ? root.accentColorDim : "transparent"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "shuffle"
                        size: 19
                        color: player.isShuffle ? root.accentColor : root.colTextSubdued
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.setShuffle(!player.isShuffle)
                    }
                }
            }

            // Prev
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 48

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "prev"
                    size: 24
                    color: root.colTextPrimary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.prevTrack()
                    }
                }
            }

            // Play / Pause
            Item {
                Layout.preferredWidth: 74
                Layout.preferredHeight: 68

                Rectangle {
                    id: playCircle
                    anchors.centerIn: parent
                    width: 66
                    height: 66
                    radius: 33
                    color: root.accentColor
                    scale: playMouse.pressed ? 0.94 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                    }

                    ArgonIcon {
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: player.isPlaying ? 0 : 2
                        name: player.isPlaying ? "pause" : "play"
                        size: 26
                        color: (typeof window !== "undefined" && window.contrastOn) ? window.contrastOn(root.accentColor) : "#0B0C10"
                    }
                }

                MouseArea {
                    id: playMouse
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.togglePlay()
                    }
                }
            }

            // Next
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 48

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "next"
                    size: 24
                    color: root.colTextPrimary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.nextTrack()
                    }
                }
            }

            // Repeat (RepeatMode::None=0, RepeatMode::One=1, RepeatMode::All=2)
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 48

                Rectangle {
                    anchors.centerIn: parent
                    width: 40
                    height: 40
                    radius: 20
                    color: player.repeatMode !== 0 ? root.accentColorDim : "transparent"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "repeat"
                        size: 19
                        color: player.repeatMode !== 0 ? root.accentColor : root.colTextSubdued
                    }

                    Rectangle {
                        visible: player.repeatMode === 1
                        width: 14
                        height: 14
                        radius: 7
                        color: root.accentColor
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 2

                        Text {
                            anchors.centerIn: parent
                            text: "1"
                            font.pixelSize: 9
                            font.bold: true
                            color: (typeof window !== "undefined" && window.contrastOn) ? window.contrastOn(root.accentColor) : "#0B0C10"
                        }
                    }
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

        // Нижняя панель действий: ТОЛЬКО Текст, Очередь, Эквалайзер (открывают отдельные окна)
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            spacing: 10
            Layout.topMargin: 4

            // 1. Текст
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 16
                color: lyricsMouse.pressed ? Qt.rgba(1, 1, 1, 0.14) : root.colGlass
                border.color: root.colBorderGlass
                border.width: 1

                RowLayout {
                    anchors.centerIn: parent
                    spacing: 7

                    ArgonIcon {
                        name: "lyrics"
                        size: 16
                        color: root.accentColor
                    }

                    Text {
                        text: "Текст"
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: root.colTextPrimary
                    }
                }

                MouseArea {
                    id: lyricsMouse
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        lyricsPopup.open()
                        if (player.currentLyrics === "") {
                            player.fetchLyrics()
                        }
                    }
                }
            }

            // 2. Очередь
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 16
                color: queueMouse.pressed ? Qt.rgba(1, 1, 1, 0.14) : root.colGlass
                border.color: root.colBorderGlass
                border.width: 1

                RowLayout {
                    anchors.centerIn: parent
                    spacing: 7

                    ArgonIcon {
                        name: "queue"
                        size: 16
                        color: root.accentColor
                    }

                    Text {
                        text: "Очередь"
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: root.colTextPrimary
                    }
                }

                MouseArea {
                    id: queueMouse
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        player.refreshQueue()
                        queueSheet.open()
                    }
                }
            }

            // 3. Эквалайзер
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: 16
                color: eqMouse.pressed ? Qt.rgba(1, 1, 1, 0.14) : root.colGlass
                border.color: player.isEqualizerEnabled ? root.accentColor : root.colBorderGlass
                border.width: 1

                RowLayout {
                    anchors.centerIn: parent
                    spacing: 7

                    ArgonIcon {
                        name: "sliders"
                        size: 16
                        color: player.isEqualizerEnabled ? root.accentColor : root.colTextPrimary
                    }

                    Text {
                        text: "Эквалайзер"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: player.isEqualizerEnabled ? root.accentColor : root.colTextPrimary
                    }
                }

                MouseArea {
                    id: eqMouse
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        root.openEqualizer()
                    }
                }
            }
        }
    }

    // =========================================================================
    // Отдельное окно текста песни (Lyrics Sheet)
    // =========================================================================
    Popup {
        id: lyricsPopup
        width: parent ? parent.width : 400
        height: parent ? Math.min(parent.height * 0.84, 620) : 560
        y: parent ? (parent.height - height) : 0
        modal: true
        focus: true
        z: 5000
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            color: root.colBgSurfaceElevated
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

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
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

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "Текст песни"
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        color: root.colTextPrimary
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        text: player.currentArtist !== "" ? (player.currentArtist + " — " + player.currentTitle) : player.currentTitle
                        font.pixelSize: 12
                        color: root.colTextSecondary
                        Layout.fillWidth: true
                        elide: Text.ElideRight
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
                        onClicked: lyricsPopup.close()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: root.colBorderInner
            }

            Flickable {
                id: lyricsFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: lyricsText.implicitHeight + 48
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                synchronousDrag: true
                maximumFlickVelocity: 8500
                flickDeceleration: 2100

                Text {
                    id: lyricsText
                    width: lyricsFlick.width
                    text: player.currentLyrics !== "" ? player.currentLyrics : "Текст загружается или не найден"
                    font.pixelSize: 15
                    lineHeight: 1.55
                    color: player.currentLyrics !== "" ? root.colTextPrimary : root.colTextSecondary
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }

    // =========================================================================
    // Отдельное окно очереди воспроизведения (Queue Sheet)
    // =========================================================================
    QueueSheet {
        id: queueSheet
        z: 5000
    }
}
