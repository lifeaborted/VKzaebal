import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Effects

ApplicationWindow {
    id: window
    visible: true
    width: 420
    height: 820
    title: "VKAudioPlayer"
    color: window.colBgBase

    Keys.priority: Keys.BeforeItem
    Keys.onBackPressed: function(event) {
        event.accepted = true
        window.handleBackNavigation()
    }
    Keys.onReleased: function(event) {
        if (event.key === Qt.Key_Back) {
            event.accepted = true
        }
    }

    function handleBackNavigation() {
        if (onboardingScreen.visible && onboardingScreen.opacity > 0) {
            player.completeOnboarding()
            return
        }
        if (colorPickerSheet.visible) {
            colorPickerSheet.close()
            return
        }
        if (player.isWebViewAuthOpen) {
            player.closeWebViewAuth()
            return
        }
        if (logsDialog.opened) {
            logsDialog.close()
            return
        }
        if (authDialog.opened) {
            authDialog.close()
            return
        }
        if (createPlaylistDialog.opened) {
            createPlaylistDialog.close()
            return
        }
        if (addToPlaylistDialog.opened) {
            addToPlaylistDialog.close()
            return
        }
        if (networkPlaylistModal.opened) {
            networkPlaylistModal.close()
            return
        }
        if (trackActionSheet.opened) {
            trackActionSheet.close()
            return
        }
        if (sortSheet.opened) {
            sortSheet.close()
            return
        }
        if (equalizerSheet.opened) {
            equalizerSheet.close()
            return
        }
        if (nowPlayingSheet.opened) {
            nowPlayingSheet.close()
            return
        }
        if (subScreen.isOpen) {
            subScreen.goBack()
            return
        }
        if (window.currentTab !== 0) {
            window.currentTab = 0
            player.setActiveTabIndex(0)
            return
        }
        player.minimizeApp()
    }

    // -------------------------------------------------------------------------
    // Состояние и семантические токены Obsidian Glass
    // -------------------------------------------------------------------------
    property int currentTab: 0 // 0: Главная, 1: Поиск, 2: Распознавание, 3: Медиатека, 4: Настройки
    property string activeSourceFilter: (player && player.currentSource && player.currentSource !== "") ? player.currentSource : "All"
    property string libraryFilter: "all"
    property bool showAllHomeRecommendations: false

    readonly property int bottomOverlayClearance: (miniPlayerBar.visible && !miniPlayerBar.isDismissed) ? 164 : 96

    function contrastOn(c) {
        var col = Qt.color(c)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        var lum = 0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)
        return lum > 0.1855 ? "#0B0C10" : "#F5F6F8"
    }

    function activateSearchTab(initialText) {
        window.currentTab = 1
        if (subScreen.isOpen) subScreen.isOpen = false
        if (initialText !== undefined && initialText !== null && initialText !== "") {
            searchTextInput.text = initialText
            player.search(initialText)
        }
    }

    onActiveSourceFilterChanged: {
        window.showAllHomeRecommendations = false
        if (player && activeSourceFilter && player.currentSource !== activeSourceFilter) {
            player.switchSource(activeSourceFilter)
        }
    }

    Component.onCompleted: {
        if (player && player.currentSource && player.currentSource !== "") {
            window.activeSourceFilter = player.currentSource
        }
    }

    onCurrentTabChanged: {
        if (player) player.setActiveTabIndex(currentTab)
        if (subScreen.isOpen) subScreen.isOpen = false
        if (currentTab === 4 && player) {
            player.refreshStorageInfo()
        }
    }

    property int selectedTrackIndex: -1
    property int selectedRecIndex: -1
    property string selectedTrackTitle: ""
    property string selectedTrackArtist: ""
    property bool selectedTrackIsLibrary: false

    function getSourceName(src) {
        if (!src) return "Все источники"
        var s = src.toUpperCase()
        if (s === "ALL") return "Все источники"
        if (s === "VK") return "ВКонтакте"
        if (s === "SOUNDCLOUD") return "SoundCloud"
        if (s === "YANDEX") return "Яндекс Музыка"
        if (s === "YOUTUBE") return "YouTube Music"
        if (s === "SPOTIFY") return "Spotify"
        if (s === "OFFLINE") return "Скачанные"
        if (src.indexOf("Custom:") === 0) return src.substring(7)
        return src
    }

    function getSourceShortName(src) {
        if (!src) return "Все"
        var s = src.toUpperCase()
        if (s === "ALL") return "Все"
        if (s === "VK") return "VK"
        if (s === "SOUNDCLOUD") return "SoundCloud"
        if (s === "YANDEX") return "Яндекс"
        if (s === "YOUTUBE") return "YouTube"
        if (s === "SPOTIFY") return "Spotify"
        if (s === "OFFLINE") return "Оффлайн"
        if (src.indexOf("Custom:") === 0) return src.substring(7)
        return src
    }

    function showToast(msg) {
        toastItem.show(msg)
    }

    readonly property bool isCurrentSourceFilterAuthorized: {
        var _vk = player ? player.isVkAuthorized : false
        var _sc = player ? player.isSoundCloudAuthorized : false
        var _ya = player ? player.isYandexAuthorized : false
        var _yt = player ? player.isYouTubeAuthorized : false
        return player ? player.isSourceAuthorized(window.activeSourceFilter) : true
    }

    // Пользовательские роли цвета Obsidian Glass
    readonly property color colBgBase: (player && player.themeBaseColor) ? Qt.color(player.themeBaseColor) : "#0B0C10"
    readonly property color colBgSurfaceElevated: (player && player.themeSurfaceColor) ? Qt.color(player.themeSurfaceColor) : "#15171E"
    readonly property color colGlassBase: (player && player.themeGlassColor) ? Qt.color(player.themeGlassColor) : "#181A22"
    readonly property color colGlass: Qt.rgba(colGlassBase.r, colGlassBase.g, colGlassBase.b, 0.94)
    readonly property color colGlassStrong: Qt.rgba(colGlassBase.r, colGlassBase.g, colGlassBase.b, 0.98)
    readonly property color colAccentGreen: (player && player.themeAccentColor) ? Qt.color(player.themeAccentColor) : "#47B881"
    readonly property color colAccentActive: (player && player.isSourceReactiveAccent) ? Qt.color(player.getSourceColor(player.currentTrackSource || player.searchSource)) : colAccentGreen
    readonly property bool isAmbientGlowEnabled: (player !== null && typeof player.isAmbientGlowEnabled !== "undefined") ? player.isAmbientGlowEnabled : true

    readonly property color colBgSurface: Qt.darker(colBgBase, 0.92)
    readonly property color colBgHighlight: Qt.lighter(colBgSurfaceElevated, 1.32)
    readonly property color colBorderShell: "#18FFFFFF"
    readonly property color colBorderGlass: "#24FFFFFF"
    readonly property color colBorderInner: "#0FFFFFFF"
    readonly property color colAccentGreenDim: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.16)
    readonly property color colAccentGreenHl: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.10)
    readonly property color colAccentActiveDim: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.16)
    readonly property color colAccentActiveHl: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.10)
    readonly property color colTextPrimary: "#F5F6F8"
    readonly property color colTextSecondary: "#9EA4B0"
    readonly property color colTextSubdued: "#7C8290"

    // -------------------------------------------------------------------------
    // ОСНОВНОЙ КОНТЕЙНЕР
    // -------------------------------------------------------------------------
    Item {
        id: rootContentItem
        anchors.fill: parent
        focus: true

        Keys.priority: Keys.BeforeItem
        Keys.onBackPressed: function(event) {
            event.accepted = true
            window.handleBackNavigation()
        }
        Keys.onReleased: function(event) {
            if (event.key === Qt.Key_Back) {
                event.accepted = true
            }
        }

        // Общий фон
        Rectangle {
            anchors.fill: parent
            color: window.colBgBase
            z: -2
        }

        // Мягкое фоновое свечение от текущей обложки вверху экрана
        Item {
            id: ambientWash
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 300
            visible: window.isAmbientGlowEnabled && window.currentTab !== 4 && ambientSrcImg.status === Image.Ready
            clip: true
            z: -1

            Image {
                id: ambientSrcImg
                anchors.fill: parent
                source: player ? player.currentCoverUrl : ""
                sourceSize: Qt.size(96, 96)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                visible: false
            }

            MultiEffect {
                anchors.fill: parent
                anchors.margins: -36
                source: ambientSrcImg
                blurEnabled: true
                blur: 1.0
                blurMax: 64
                saturation: 0.35
                opacity: 0.34
            }

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(window.colBgBase.r, window.colBgBase.g, window.colBgBase.b, 0.18) }
                    GradientStop { position: 0.92; color: window.colBgBase }
                    GradientStop { position: 1.0; color: window.colBgBase }
                }
            }
        }

        // ---------------------------------------------------------------------
        // ВЕРХНЯЯ ШАПКА (с выпадающим списком источника справа)
        // ---------------------------------------------------------------------
        Item {
            id: headerBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 60
            z: 15

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 16
                spacing: 10

                Text {
                    id: headerTitleText
                    text: {
                        switch (window.currentTab) {
                            case 0: return "Главная"
                            case 1: return "Поиск"
                            case 2: return "Распознавание"
                            case 3: return "Медиатека"
                            case 4: return "Настройки"
                            default: return "VKAudioPlayer"
                        }
                    }
                    font.pixelSize: 26
                    font.weight: Font.DemiBold
                    color: window.colTextPrimary
                    Layout.fillWidth: true
                }

                // Кнопки вкладки Медиатека (Импорт по ссылке + Новый плейлист)
                RowLayout {
                    visible: window.currentTab === 3
                    spacing: 8

                    Item {
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48

                        Rectangle {
                            anchors.centerIn: parent
                            width: 38
                            height: 38
                            radius: 19
                            color: libLinkMa.pressed ? Qt.rgba(1, 1, 1, 0.14) : window.colGlass
                            border.color: window.colBorderGlass
                            border.width: 1

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "link"
                                size: 17
                                color: window.colTextPrimary
                            }
                        }

                        MouseArea {
                            id: libLinkMa
                            anchors.fill: parent
                            onClicked: networkPlaylistModal.open()
                        }
                    }

                    Item {
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48

                        Rectangle {
                            anchors.centerIn: parent
                            width: 38
                            height: 38
                            radius: 19
                            color: libAddMa.pressed ? Qt.rgba(1, 1, 1, 0.14) : window.colGlass
                            border.color: window.colBorderGlass
                            border.width: 1

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "plus"
                                size: 18
                                color: window.colTextPrimary
                            }
                        }

                        MouseArea {
                            id: libAddMa
                            anchors.fill: parent
                            onClicked: createPlaylistDialog.open()
                        }
                    }
                }

                // Стеклянная пилюля выбора источника (Главная и Поиск)
                Item {
                    id: sourceFilterWrapper
                    visible: window.currentTab === 0 || window.currentTab === 1
                    Layout.preferredWidth: Math.max(82, sourceFilterRow.implicitWidth + 24)
                    Layout.preferredHeight: 48

                    readonly property string currentFilterId: window.currentTab === 0 ? window.activeSourceFilter : (player ? player.searchSource : "All")

                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: 36
                        radius: 18
                        color: srcPillMa.pressed ? Qt.rgba(1, 1, 1, 0.14) : window.colGlass
                        border.color: window.colBorderGlass
                        border.width: 1

                        RowLayout {
                            id: sourceFilterRow
                            anchors.centerIn: parent
                            spacing: 7

                            Item {
                                width: 15
                                height: 15

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "globe"
                                    size: 14
                                    color: window.colTextSecondary
                                    visible: sourceFilterWrapper.currentFilterId === "All"
                                }

                                SourceBadge {
                                    anchors.centerIn: parent
                                    sourceName: sourceFilterWrapper.currentFilterId
                                    badgeSize: 13
                                    visible: sourceFilterWrapper.currentFilterId !== "All"
                                }
                            }

                            Text {
                                text: window.getSourceShortName(sourceFilterWrapper.currentFilterId)
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: window.colTextPrimary
                            }

                            ArgonIcon {
                                name: "chevron-down"
                                size: 12
                                color: window.colTextSecondary
                            }
                        }
                    }

                    MouseArea {
                        id: srcPillMa
                        anchors.fill: parent
                        onClicked: {
                            if (player) player.triggerHaptic()
                            sourceDropdownMenu.open()
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // ОСНОВНАЯ ОБЛАСТЬ ЭКРАНОВ (прокручивается под плавающим стеклом)
        // ---------------------------------------------------------------------
        Item {
            anchors.top: headerBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            clip: true

            // Дочерний экран (Коллекция, Микс, Альбом, Плейлист)
            SubScreen {
                id: subScreen
                z: 50
                albumsList: player ? player.recommendedMixes : []

                onBackClicked: subScreen.goBack()
                onShuffleClicked: {
                    player.shuffleTracks()
                    window.showToast("Список перемешан")
                }
                onSortClicked: sortSheet.open()
                onTrackClicked: function(index) {
                    player.playTrackAtIndex(index)
                }
                onLikeClicked: function(index, isLibrary) {
                    if (isLibrary) player.removeTrackFromFavorites(index)
                    else player.addTrackToFavorites(index)
                }
                onMoreClicked: function(index, title, artist, isLibrary) {
                    trackActionSheet.trackIndex = index
                    trackActionSheet.recIndex = -1
                    trackActionSheet.trackTitle = title
                    trackActionSheet.trackArtist = artist
                    trackActionSheet.trackSource = player.getTrackSource(index)
                    trackActionSheet.isLibrary = isLibrary
                    trackActionSheet.open()
                }
                onAlbumSelected: function(albumTitle, albumArtist, albumSource, albumIndex) {
                    if (albumIndex !== undefined && albumIndex >= 0 && player.recommendedMixes && albumIndex < player.recommendedMixes.length) {
                        var mixItem = player.recommendedMixes[albumIndex]
                        if (mixItem && mixItem.isWave) {
                            player.openRecommendedMix(albumIndex)
                            subScreen.isOpen = false
                            return
                        }
                        subScreen.previousViewMode = "albums"
                        subScreen.customTracksList = []
                        player.openRecommendedMix(albumIndex)
                        subScreen.title = albumTitle
                        subScreen.subtitle = (albumArtist ? (albumArtist + " • ") : "") + window.getSourceName(albumSource || window.activeSourceFilter)
                        subScreen.viewMode = "tracks"
                        subScreen.isOpen = true
                    } else {
                        subScreen.previousViewMode = "albums"
                        subScreen.customTracksList = []
                        player.openAlbum(albumTitle, albumArtist, albumSource || window.activeSourceFilter)
                        subScreen.title = albumTitle
                        subScreen.subtitle = albumArtist + " • " + window.getSourceName(albumSource || window.activeSourceFilter)
                        subScreen.viewMode = "tracks"
                        subScreen.isOpen = true
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 0: ГЛАВНАЯ
            // =================================================================
            Flickable {
                id: homeFlickable
                visible: window.currentTab === 0
                anchors.fill: parent
                contentWidth: width
                contentHeight: homeColumn.implicitHeight + window.bottomOverlayClearance + 20
                boundsBehavior: Flickable.StopAtBounds
                synchronousDrag: true
                maximumFlickVelocity: 8500
                flickDeceleration: 2100
                pressDelay: 45
                clip: true

                ColumnLayout {
                    id: homeColumn
                    width: parent.width - 32
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 16

                    Item { height: 2 }

                    // 1. Увеличенная карточка «Избранное» (~2x) или запрос авторизации
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: window.isCurrentSourceFilterAuthorized ? 152 : 120
                        radius: 22
                        color: favTileMa.pressed ? Qt.rgba(1, 1, 1, 0.08) : window.colBgSurfaceElevated
                        border.color: !window.isCurrentSourceFilterAuthorized ? window.colAccentActive : window.colBorderShell
                        border.width: 1

                        // Вариант А: нужна авторизация
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 12
                            visible: !window.isCurrentSourceFilterAuthorized

                            SourceBadge {
                                sourceName: window.activeSourceFilter
                                badgeSize: 28
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: "Войдите в " + window.getSourceName(window.activeSourceFilter)
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                    color: window.colTextPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: "Чтобы открыть избранную медиатеку"
                                    font.pixelSize: 12
                                    color: window.colTextSecondary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Rectangle {
                                Layout.preferredHeight: 40
                                Layout.preferredWidth: 82
                                radius: 20
                                color: window.colAccentActive

                                Text {
                                    anchors.centerIn: parent
                                    text: "Войти"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: window.contrastOn(window.colAccentActive)
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    onClicked: {
                                        if (window.activeSourceFilter === "VK") {
                                            authDialog.open()
                                        } else {
                                            player.startWebViewAuth(window.activeSourceFilter)
                                        }
                                    }
                                }
                            }
                        }

                        // Вариант Б: авторизован — большая карточка коллекции
                        Item {
                            anchors.fill: parent
                            visible: window.isCurrentSourceFilterAuthorized

                            MouseArea {
                                id: favTileMa
                                anchors.fill: parent
                                onClicked: {
                                    player.openFavoritesForSource(window.activeSourceFilter)
                                    subScreen.previousViewMode = ""
                                    subScreen.customTracksList = []
                                    subScreen.title = window.getSourceName(window.activeSourceFilter)
                                    subScreen.subtitle = (window.activeSourceFilter === "Offline" ? "Скачанные треки" : (window.activeSourceFilter === "All" ? "Все источники" : "Избранное"))
                                    subScreen.viewMode = "tracks"
                                    subScreen.isOpen = true
                                }
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 18
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredHeight: 30
                                        Layout.preferredWidth: favBadgeRow.implicitWidth + 22
                                        radius: 15
                                        color: Qt.rgba(1, 1, 1, 0.08)
                                        border.color: window.colBorderShell
                                        border.width: 1

                                        RowLayout {
                                            id: favBadgeRow
                                            anchors.centerIn: parent
                                            spacing: 7

                                            ArgonIcon {
                                                name: "heart-fill"
                                                size: 13
                                                color: window.colAccentActive
                                                visible: window.activeSourceFilter === "All"
                                            }

                                            SourceBadge {
                                                sourceName: window.activeSourceFilter
                                                badgeSize: 13
                                                visible: window.activeSourceFilter !== "All"
                                            }

                                            Text {
                                                text: window.getSourceName(window.activeSourceFilter)
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                color: window.colTextPrimary
                                            }
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    Rectangle {
                                        Layout.preferredWidth: 50
                                        Layout.preferredHeight: 50
                                        radius: 25
                                        color: window.colAccentActive
                                        z: 3

                                        ArgonIcon {
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: 1.5
                                            name: "play"
                                            size: 20
                                            color: window.contrastOn(window.colAccentActive)
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: {
                                                player.triggerHaptic()
                                                player.openFavoritesForSource(window.activeSourceFilter)
                                                player.playTrackAtIndex(0)
                                            }
                                        }
                                    }
                                }

                                Item { Layout.fillHeight: true }

                                Text {
                                    text: window.activeSourceFilter === "Offline" ? "Скачанные треки" : "Избранное"
                                    font.pixelSize: 22
                                    font.weight: Font.DemiBold
                                    color: window.colTextPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    Text {
                                        text: "Открыть сохранённую коллекцию"
                                        font.pixelSize: 13
                                        color: window.colTextSecondary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    ArgonIcon {
                                        name: "chevron-right"
                                        size: 16
                                        color: window.colTextSubdued
                                    }
                                }
                            }
                        }
                    }

                    // 2. Кинематографичная карточка «Моя волна»
                    Rectangle {
                        id: waveHeroCard
                        Layout.fillWidth: true
                        Layout.preferredHeight: waveCardCol.implicitHeight + 36
                        radius: 22
                        color: window.colBgSurfaceElevated
                        border.color: (player && player.isWaveActive) ? window.colAccentActive : window.colBorderGlass
                        border.width: 1
                        clip: true

                        // Размытая подложка текущей обложки внутри карточки волны
                        Item {
                            anchors.fill: parent
                            visible: window.isAmbientGlowEnabled && waveBgImg.status === Image.Ready

                            Image {
                                id: waveBgImg
                                anchors.fill: parent
                                source: player ? player.currentCoverUrl : ""
                                sourceSize: Qt.size(96, 96)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                visible: false
                            }

                            MultiEffect {
                                anchors.fill: parent
                                anchors.margins: -24
                                source: waveBgImg
                                blurEnabled: true
                                blur: 0.9
                                blurMax: 48
                                saturation: 0.3
                                opacity: 0.42
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            color: Qt.rgba(window.colBgBase.r, window.colBgBase.g, window.colBgBase.b, 0.56)
                        }

                        ColumnLayout {
                            id: waveCardCol
                            anchors.fill: parent
                            anchors.margins: 18
                            spacing: 16

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    RowLayout {
                                        spacing: 6

                                        Rectangle {
                                            width: 7
                                            height: 7
                                            radius: 3.5
                                            color: (player && player.isWaveActive && player.isPlaying) ? window.colAccentActive : window.colTextSubdued
                                        }

                                        Text {
                                            text: (player && player.isWaveActive) ? ("В эфире • " + window.getSourceShortName(window.activeSourceFilter)) : "Бесконечный поток"
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: (player && player.isWaveActive) ? window.colAccentActive : window.colTextSecondary
                                        }
                                    }

                                    Text {
                                        text: "Моя волна"
                                        font.pixelSize: 24
                                        font.weight: Font.DemiBold
                                        color: window.colTextPrimary
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: (player && player.isWaveActive && player.currentTitle !== "" && player.currentTitle !== "Не играет")
                                              ? (player.currentArtist + " — " + player.currentTitle)
                                              : "Персональное радио"
                                        font.pixelSize: 13
                                        color: window.colTextSecondary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                // Жемчужно-белая кнопка Play/Pause
                                Rectangle {
                                    Layout.preferredWidth: 52
                                    Layout.preferredHeight: 52
                                    radius: 26
                                    color: window.colTextPrimary
                                    scale: wavePlayMa.pressed ? 0.94 : 1.0

                                    Behavior on scale {
                                        NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                                    }

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        anchors.horizontalCenterOffset: (player && player.isWaveActive && player.isPlaying) ? 0 : 1.5
                                        name: (player && player.isWaveActive && player.isPlaying) ? "pause" : "play"
                                        size: 20
                                        color: "#0B0C10"
                                    }

                                    MouseArea {
                                        id: wavePlayMa
                                        anchors.fill: parent
                                        onClicked: {
                                            player.triggerHaptic()
                                            player.toggleMyWave(window.activeSourceFilter)
                                        }
                                    }
                                }
                            }

                            // Чипы настроения
                            Flickable {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                contentWidth: moodChipsRow.implicitWidth
                                contentHeight: 34
                                boundsBehavior: Flickable.StopAtBounds
                                flickableDirection: Flickable.HorizontalFlick
                                synchronousDrag: true
                                maximumFlickVelocity: 8500
                                flickDeceleration: 2100
                                clip: true

                                RowLayout {
                                    id: moodChipsRow
                                    height: parent.height
                                    spacing: 6

                                    Repeater {
                                        model: [
                                            { id: "default", label: "По вкусу" },
                                            { id: "discover", label: "Открытия" },
                                            { id: "familiar", label: "Знакомое" },
                                            { id: "recent", label: "Недавнее" }
                                        ]

                                        delegate: Rectangle {
                                            readonly property bool isMoodSelected: (player ? player.waveMood : "default") === modelData.id
                                            height: 32
                                            width: moodChipText.implicitWidth + 18
                                            radius: 16
                                            color: isMoodSelected ? window.colTextPrimary : Qt.rgba(0.04, 0.05, 0.07, 0.56)
                                            border.color: isMoodSelected ? window.colTextPrimary : window.colBorderGlass

                                            Text {
                                                id: moodChipText
                                                anchors.centerIn: parent
                                                text: modelData.label
                                                font.pixelSize: 11
                                                font.weight: isMoodSelected ? Font.DemiBold : Font.Medium
                                                color: isMoodSelected ? "#0B0C10" : window.colTextPrimary
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.topMargin: -8
                                                anchors.bottomMargin: -8
                                                onClicked: {
                                                    player.triggerHaptic()
                                                    player.setWaveMood(modelData.id)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 3. Подборки и миксы
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        visible: player && player.recommendedMixes && player.recommendedMixes.length > 0

                        Text {
                            text: "Подборки и миксы"
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        Item {
                            Layout.preferredWidth: mixesAllText.implicitWidth + 16
                            Layout.preferredHeight: 48

                            Text {
                                id: mixesAllText
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Все"
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    subScreen.title = "Подборки и миксы"
                                    subScreen.subtitle = window.getSourceName(window.activeSourceFilter)
                                    subScreen.albumsList = player.recommendedMixes
                                    subScreen.customTracksList = []
                                    subScreen.previousViewMode = ""
                                    subScreen.viewMode = "albums"
                                    subScreen.isOpen = true
                                }
                            }
                        }
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 86
                        visible: player && player.recommendedMixes && player.recommendedMixes.length > 0
                        contentWidth: albumsRow.implicitWidth + 4
                        contentHeight: 86
                        boundsBehavior: Flickable.StopAtBounds
                        flickableDirection: Flickable.HorizontalFlick
                        synchronousDrag: true
                        maximumFlickVelocity: 8500
                        flickDeceleration: 2100
                        clip: true

                        Row {
                            id: albumsRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 10

                            Repeater {
                                model: player ? player.recommendedMixes : []

                                delegate: Rectangle {
                                    width: 204
                                    height: 76
                                    radius: 16
                                    color: mixCardMa.pressed ? Qt.rgba(1, 1, 1, 0.08) : (modelData.color || window.colBgSurfaceElevated)
                                    border.color: window.colBorderShell
                                    border.width: 1

                                    MouseArea {
                                        id: mixCardMa
                                        anchors.fill: parent
                                        onClicked: {
                                            player.triggerHaptic()
                                            if (modelData.isWave) {
                                                player.openRecommendedMix(index)
                                            } else {
                                                subScreen.previousViewMode = ""
                                                subScreen.customTracksList = []
                                                player.openRecommendedMix(index)
                                                subScreen.title = modelData.title || "Подборка"
                                                subScreen.subtitle = (modelData.subtitle ? (modelData.subtitle + " • ") : "") + window.getSourceName(modelData.source)
                                                subScreen.viewMode = "tracks"
                                                subScreen.isOpen = true
                                            }
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 10

                                        Rectangle {
                                            Layout.preferredWidth: 56
                                            Layout.preferredHeight: 56
                                            radius: 11
                                            color: Qt.rgba(0, 0, 0, 0.25)
                                            border.color: window.colBorderShell
                                            clip: true

                                            Image {
                                                id: mixCoverImg
                                                anchors.fill: parent
                                                source: modelData.coverUrl || ""
                                                sourceSize: Qt.size(128, 128)
                                                fillMode: Image.PreserveAspectCrop
                                                asynchronous: true
                                                visible: source !== "" && status === Image.Ready
                                            }

                                            ArgonIcon {
                                                anchors.centerIn: parent
                                                name: modelData.isWave ? "radar" : "disc"
                                                size: 24
                                                color: modelData.isWave ? window.colAccentActive : "#565C6E"
                                                visible: !mixCoverImg.visible
                                            }

                                            Rectangle {
                                                anchors.bottom: parent.bottom
                                                anchors.left: parent.left
                                                anchors.margins: 3
                                                width: 18
                                                height: 18
                                                radius: 6
                                                color: Qt.rgba(0.04, 0.05, 0.07, 0.80)
                                                border.color: window.colBorderShell
                                                border.width: 1

                                                SourceBadge {
                                                    anchors.centerIn: parent
                                                    sourceName: modelData.source || "VK"
                                                    badgeSize: 10
                                                }
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            Text {
                                                text: modelData.title || "Подборка"
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                color: window.colTextPrimary
                                                wrapMode: Text.WordWrap
                                                maximumLineCount: 2
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }

                                            Text {
                                                text: modelData.subtitle || modelData.artist || window.getSourceName(modelData.source)
                                                font.pixelSize: 11
                                                color: window.colTextSecondary
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 4. Рекомендации (первичный рендер ограничен 10 элементами)
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        spacing: 8

                        Text {
                            text: "Рекомендации"
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        Rectangle {
                            Layout.preferredWidth: recRefreshRow.implicitWidth + 24
                            Layout.preferredHeight: 34
                            radius: 17
                            color: recRefreshMa.pressed ? Qt.rgba(1, 1, 1, 0.12) : window.colBgSurfaceElevated
                            border.color: window.colBorderShell

                            RowLayout {
                                id: recRefreshRow
                                anchors.centerIn: parent
                                spacing: 6

                                ArgonIcon {
                                    name: "refresh"
                                    size: 13
                                    color: (player && player.isLoadingRecommendations) ? window.colAccentActive : window.colTextSecondary
                                }

                                Text {
                                    text: (player && player.isLoadingRecommendations) ? "Загрузка" : "Обновить"
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    color: window.colTextSecondary
                                }
                            }

                            MouseArea {
                                id: recRefreshMa
                                anchors.fill: parent
                                anchors.topMargin: -7
                                anchors.bottomMargin: -7
                                onClicked: {
                                    player.triggerHaptic()
                                    window.showAllHomeRecommendations = false
                                    player.refreshHomeRecommendations(window.activeSourceFilter)
                                }
                            }
                        }
                    }

                    // Заглушка загрузки / пустого списка
                    Rectangle {
                        Layout.fillWidth: true
                        height: 84
                        radius: 16
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell
                        visible: !player || !player.recommendedTracks || player.recommendedTracks.length === 0

                        RowLayout {
                            anchors.centerIn: parent
                            spacing: 10

                            BusyIndicator {
                                running: player ? player.isLoadingRecommendations : false
                                visible: running
                                width: 22
                                height: 22
                            }

                            Text {
                                text: (player && player.isLoadingRecommendations)
                                      ? "Подбираем треки..."
                                      : "Нажмите «Обновить» для загрузки рекомендаций"
                                font.pixelSize: 13
                                color: window.colTextSecondary
                            }
                        }
                    }

                    // Список рекомендаций (сначала 10, далее по кнопке «Показать все»)
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        visible: player && player.recommendedTracks && player.recommendedTracks.length > 0

                        readonly property int totalCount: (player && player.recommendedTracks) ? player.recommendedTracks.length : 0
                        readonly property var visibleList: window.showAllHomeRecommendations
                                                           ? ((player && player.recommendedTracks) ? player.recommendedTracks : [])
                                                           : ((player && player.recommendedTracks) ? player.recommendedTracks.slice(0, 10) : [])

                        Repeater {
                            model: parent.visibleList

                            delegate: TrackDelegate {
                                Layout.fillWidth: true

                                onTrackClicked: {
                                    player.playRecommendedTrackAt(index)
                                }
                                onLikeClicked: {
                                    player.triggerHaptic()
                                    player.toggleRecommendedFavorite(index)
                                }
                                onMoreClicked: {
                                    trackActionSheet.trackIndex = -1
                                    trackActionSheet.recIndex = index
                                    trackActionSheet.trackTitle = modelData.title || "Трек"
                                    trackActionSheet.trackArtist = modelData.artist || ""
                                    trackActionSheet.trackSource = modelData.source || window.activeSourceFilter
                                    trackActionSheet.isLibrary = modelData.isLibrary
                                    trackActionSheet.open()
                                }
                            }
                        }

                        // Кнопка раскрытия остальных рекомендаций
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.topMargin: 10
                            Layout.preferredHeight: 48
                            radius: 14
                            visible: parent.totalCount > 10 && !window.showAllHomeRecommendations
                            color: showAllRecMa.pressed ? Qt.rgba(1, 1, 1, 0.12) : window.colBgSurfaceElevated
                            border.color: window.colBorderShell

                            Text {
                                anchors.centerIn: parent
                                text: "Показать все (" + parent.parent.totalCount + ")"
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: window.colTextPrimary
                            }

                            MouseArea {
                                id: showAllRecMa
                                anchors.fill: parent
                                onClicked: {
                                    player.triggerHaptic()
                                    window.showAllHomeRecommendations = true
                                }
                            }
                        }
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 1: ПОИСК
            // =================================================================
            ColumnLayout {
                id: searchTabContainer
                visible: window.currentTab === 1
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12

                // Поле ввода поиска
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    radius: 14
                    color: window.colBgSurfaceElevated
                    border.color: searchTextInput.activeFocus ? window.colBorderGlass : window.colBorderShell
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 4
                        spacing: 10

                        ArgonIcon {
                            name: "search"
                            size: 17
                            color: window.colTextSubdued
                        }

                        TextField {
                            id: searchTextInput
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            verticalAlignment: TextInput.AlignVCenter
                            color: window.colTextPrimary
                            font.pixelSize: 14
                            background: Item {}
                            leftPadding: 0
                            rightPadding: 0
                            topPadding: 0
                            bottomPadding: 0

                            Text {
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Треки, артисты, альбомы"
                                font.pixelSize: 14
                                color: window.colTextSubdued
                                visible: !searchTextInput.text && !searchTextInput.inputMethodComposing
                            }
                            onAccepted: {
                                searchDebounce.stop()
                                focus = false
                                Qt.inputMethod.hide()
                                player.search(text)
                            }
                            onTextEdited: {
                                if (text.trim().length >= 2) {
                                    searchDebounce.restart()
                                }
                            }

                            Timer {
                                id: searchDebounce
                                interval: 450
                                onTriggered: player.search(searchTextInput.text.trim())
                            }
                        }

                        Item {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            visible: searchTextInput.text !== ""

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 14
                                color: window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: searchTextInput.text = ""
                            }
                        }
                    }
                }

                // Состояние 1: История поиска
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: searchTextInput.text.trim() === ""
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            text: "Недавнее"
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        Item {
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            visible: player && player.searchHistory && player.searchHistory.length > 0

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "trash"
                                size: 16
                                color: window.colTextSubdued
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: player.clearSearchHistory()
                            }
                        }
                    }

                    ListView {
                        id: searchHistoryList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 0
                        boundsBehavior: Flickable.StopAtBounds
                        synchronousDrag: true
                        maximumFlickVelocity: 8500
                        flickDeceleration: 2100
                        visible: player && player.searchHistory && player.searchHistory.length > 0
                        model: player ? player.searchHistory : []

                        delegate: Rectangle {
                            width: searchHistoryList.width
                            height: 48
                            radius: 10
                            color: histItemMouse.pressed ? Qt.rgba(1, 1, 1, 0.05) : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 0
                                spacing: 12

                                ArgonIcon {
                                    name: "search"
                                    size: 15
                                    color: window.colTextSubdued
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData
                                    font.pixelSize: 14
                                    color: window.colTextPrimary
                                    elide: Text.ElideRight
                                }

                                Item {
                                    Layout.preferredWidth: 48
                                    Layout.preferredHeight: 48

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "close"
                                        size: 13
                                        color: window.colTextSubdued
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: player.removeSearchHistoryItem(index)
                                    }
                                }
                            }

                            MouseArea {
                                id: histItemMouse
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                anchors.rightMargin: 48
                                onClicked: {
                                    searchTextInput.text = modelData
                                    player.search(modelData)
                                }
                            }

                            Rectangle {
                                anchors.bottom: parent.bottom
                                anchors.left: parent.left
                                anchors.leftMargin: 32
                                anchors.right: parent.right
                                height: 1
                                color: window.colBorderInner
                            }
                        }

                        footer: Item {
                            width: searchHistoryList.width
                            height: window.bottomOverlayClearance
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !player || !player.searchHistory || player.searchHistory.length === 0
                        spacing: 10

                        Item { Layout.fillHeight: true }

                        ArgonIcon {
                            Layout.alignment: Qt.AlignHCenter
                            name: "search"
                            size: 42
                            color: window.colTextSubdued
                            opacity: 0.4
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "История поиска пуста"
                            font.pixelSize: 15
                            font.weight: Font.Medium
                            color: window.colTextSecondary
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Введите название трека, артиста или альбома"
                            font.pixelSize: 12
                            color: window.colTextSubdued
                        }

                        Item { Layout.fillHeight: true }
                        Item { height: window.bottomOverlayClearance }
                    }
                }

                // Состояние 2: Результаты поиска
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: searchTextInput.text.trim() !== ""
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            text: searchTextInput.text
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: window.colTextSecondary
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: window.getSourceShortName(player.searchSource)
                            font.pixelSize: 12
                            color: window.colAccentActive
                        }
                    }

                    ListView {
                        id: searchListView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        model: trackModel
                        clip: true
                        spacing: 0
                        boundsBehavior: Flickable.StopAtBounds
                        synchronousDrag: true
                        maximumFlickVelocity: 8500
                        flickDeceleration: 2100
                        cacheBuffer: 960
                        pressDelay: 45

                        onContentYChanged: {
                            if (moving && contentY + height >= contentHeight - 400) {
                                if (player && player.canLoadMore && !player.isLoadingMore) {
                                    player.loadMoreSearchResults()
                                }
                            }
                        }

                        onMovementEnded: {
                            if (atYEnd && player && player.canLoadMore && !player.isLoadingMore) {
                                player.loadMoreSearchResults()
                            }
                        }

                        delegate: TrackDelegate {
                            width: searchListView.width

                            onTrackClicked: player.playTrackAtIndex(model.index)
                            onLikeClicked: {
                                if (model.isLibrary) player.removeTrackFromFavorites(model.index)
                                else player.addTrackToFavorites(model.index)
                            }
                            onMoreClicked: {
                                trackActionSheet.trackIndex = model.index
                                trackActionSheet.recIndex = -1
                                trackActionSheet.trackTitle = model.title || "Трек"
                                trackActionSheet.trackArtist = model.artist || ""
                                trackActionSheet.trackSource = model.source || player.searchSource
                                trackActionSheet.isLibrary = model.isLibrary
                                trackActionSheet.open()
                            }
                        }

                        footer: Item {
                            width: searchListView.width
                            height: window.bottomOverlayClearance + ((player && player.isLoadingMore) ? 48 : 0)

                            BusyIndicator {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.top: parent.top
                                anchors.topMargin: 10
                                visible: player ? player.isLoadingMore : false
                                running: visible
                                width: 28
                                height: 28
                            }
                        }
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 2: РАСПОЗНАВАНИЕ (Shazam)
            // =================================================================
            ColumnLayout {
                id: shazamTabContainer
                visible: window.currentTab === 2
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.bottomMargin: window.bottomOverlayClearance
                spacing: 24

                Item { Layout.fillHeight: true }

                Item {
                    Layout.alignment: Qt.AlignHCenter
                    width: 220
                    height: 220

                    Rectangle {
                        id: pulseRing1
                        anchors.centerIn: parent
                        width: 176
                        height: 176
                        radius: 88
                        color: "transparent"
                        border.color: player.isShazamRecognizing ? window.colAccentActive : window.colBorderGlass
                        border.width: 1.5
                        opacity: player.isShazamRecognizing ? 0.65 : 0.25
                        scale: player.isShazamRecognizing ? 1.18 : 0.94

                        Behavior on scale {
                            NumberAnimation { duration: 360; easing.type: Easing.OutCubic }
                        }
                        Behavior on opacity {
                            NumberAnimation { duration: 280; easing.type: Easing.OutCubic }
                        }
                    }

                    Rectangle {
                        id: pulseRing2
                        anchors.centerIn: parent
                        width: 220
                        height: 220
                        radius: 110
                        color: "transparent"
                        border.color: player.isShazamRecognizing ? window.colAccentActive : window.colBorderShell
                        border.width: 1
                        opacity: player.isShazamRecognizing ? 0.35 : 0.16
                        scale: player.isShazamRecognizing ? 1.24 : 0.96

                        Behavior on scale {
                            NumberAnimation { duration: 400; easing.type: Easing.OutCubic }
                        }
                        Behavior on opacity {
                            NumberAnimation { duration: 320; easing.type: Easing.OutCubic }
                        }
                    }

                    Rectangle {
                        id: radarCenterBtn
                        anchors.centerIn: parent
                        width: 104
                        height: 104
                        radius: 52
                        color: player.isShazamRecognizing ? window.colAccentActive : window.colGlass
                        border.color: player.isShazamRecognizing ? window.colAccentActive : window.colBorderGlass
                        border.width: 1.5
                        scale: radarBtnMa.pressed ? 0.94 : 1.0

                        Behavior on scale {
                            NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                        }

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "radar"
                            size: 40
                            color: player.isShazamRecognizing ? window.contrastOn(window.colAccentActive) : window.colTextPrimary
                        }

                        MouseArea {
                            id: radarBtnMa
                            anchors.fill: parent
                            onClicked: {
                                player.triggerHaptic()
                                if (player.isShazamRecognizing) player.resetShazam()
                                else player.startShazamRecognition()
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 6

                    Text {
                        text: player.isShazamRecognizing
                              ? "Слушаю..."
                              : (player.shazamResultTitle !== "" ? "Трек найден" : "Распознавание музыки")
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                        color: window.colTextPrimary
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Text {
                        text: player.shazamStatus !== "" ? player.shazamStatus : "Нажмите на кнопку для поиска трека"
                        font.pixelSize: 13
                        color: window.colTextSecondary
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: 280
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 82
                    radius: 18
                    color: window.colBgSurfaceElevated
                    border.color: window.colAccentActive
                    border.width: 1
                    visible: player.shazamResultTitle !== ""

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 12

                        Rectangle {
                            Layout.preferredWidth: 52
                            Layout.preferredHeight: 52
                            radius: 12
                            color: window.colBgHighlight

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "disc"
                                size: 24
                                color: window.colAccentActive
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: player.shazamResultTitle
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                color: window.colTextPrimary
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: player.shazamResultArtist
                                font.pixelSize: 12
                                color: window.colTextSecondary
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Rectangle {
                            Layout.preferredHeight: 42
                            Layout.preferredWidth: btnShazamSearchRow.implicitWidth + 24
                            radius: 21
                            color: window.colAccentActive

                            RowLayout {
                                id: btnShazamSearchRow
                                anchors.centerIn: parent
                                spacing: 6

                                ArgonIcon {
                                    name: "search"
                                    size: 14
                                    color: window.contrastOn(window.colAccentActive)
                                }

                                Text {
                                    text: "Найти"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: window.contrastOn(window.colAccentActive)
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -3
                                onClicked: {
                                    player.searchSource = "All"
                                    window.activateSearchTab(player.shazamResultTitle + " " + player.shazamResultArtist)
                                }
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // =================================================================
            // ВКЛАДКА 3: МЕДИАТЕКА
            // =================================================================
            ColumnLayout {
                id: libraryTabContainer
                visible: window.currentTab === 3
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: [
                            { id: "all", name: "Все" },
                            { id: "custom", name: "Свои" },
                            { id: "saved", name: "Сохранённые" }
                        ]

                        delegate: Rectangle {
                            height: 34
                            width: chipText.implicitWidth + 28
                            radius: 17
                            color: window.libraryFilter === modelData.id ? window.colTextPrimary : window.colBgSurfaceElevated
                            border.color: window.libraryFilter === modelData.id ? window.colTextPrimary : window.colBorderShell

                            Text {
                                id: chipText
                                anchors.centerIn: parent
                                text: modelData.name
                                font.pixelSize: 13
                                font.weight: window.libraryFilter === modelData.id ? Font.DemiBold : Font.Medium
                                color: window.libraryFilter === modelData.id ? "#0B0C10" : window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                anchors.topMargin: -7
                                anchors.bottomMargin: -7
                                onClicked: window.libraryFilter = modelData.id
                            }
                        }
                    }
                }

                ListView {
                    id: playlistListView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    boundsBehavior: Flickable.StopAtBounds
                    synchronousDrag: true
                    maximumFlickVelocity: 8500
                    flickDeceleration: 2100
                    cacheBuffer: 960
                    visible: playlistListView.count > 0

                    model: window.libraryFilter === "saved" ? [] : player.customPlaylists

                    delegate: Rectangle {
                        width: playlistListView.width
                        height: 68
                        radius: 16
                        color: plRowMa.pressed ? Qt.rgba(1, 1, 1, 0.08) : window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 4
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 44
                                Layout.preferredHeight: 44
                                radius: 10
                                color: window.colBgHighlight

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "queue"
                                    size: 18
                                    color: window.colAccentActive
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: modelData
                                    font.pixelSize: 15
                                    font.weight: Font.Medium
                                    color: window.colTextPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: "Плейлист"
                                    font.pixelSize: 12
                                    color: window.colTextSecondary
                                }
                            }

                            Item {
                                Layout.preferredWidth: 48
                                Layout.preferredHeight: 48

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "trash"
                                    size: 16
                                    color: window.colTextSubdued
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: player.deletePlaylist(modelData)
                                }
                            }
                        }

                        MouseArea {
                            id: plRowMa
                            anchors.fill: parent
                            anchors.rightMargin: 52
                            onClicked: {
                                player.playCustomPlaylist(modelData)
                                subScreen.previousViewMode = ""
                                subScreen.customTracksList = []
                                subScreen.title = modelData
                                subScreen.subtitle = "Плейлист"
                                subScreen.viewMode = "tracks"
                                subScreen.isOpen = true
                            }
                        }
                    }

                    footer: Item {
                        width: playlistListView.width
                        height: window.bottomOverlayClearance
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 136
                    radius: 18
                    color: window.colBgSurfaceElevated
                    border.color: window.colBorderShell
                    visible: playlistListView.count === 0

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 12

                        Text {
                            text: window.libraryFilter === "saved" ? "Нет сохранённых плейлистов" : "Нет созданных плейлистов"
                            font.pixelSize: 14
                            color: window.colTextSecondary
                            Layout.alignment: Qt.AlignHCenter
                        }

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 168
                            Layout.preferredHeight: 44
                            radius: 22
                            color: window.colAccentActive

                            Text {
                                anchors.centerIn: parent
                                text: "Создать плейлист"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: window.contrastOn(window.colAccentActive)
                            }

                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -2
                                onClicked: createPlaylistDialog.open()
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true; visible: playlistListView.count === 0 }
            }

            // =================================================================
            // ВКЛАДКА 4: НАСТРОЙКИ (без эквалайзера, с описанием ролей цветов)
            // =================================================================
            Flickable {
                id: settingsFlickable
                visible: window.currentTab === 4
                anchors.fill: parent
                contentWidth: width
                contentHeight: settingsCol.implicitHeight + window.bottomOverlayClearance + 24
                boundsBehavior: Flickable.StopAtBounds
                synchronousDrag: true
                maximumFlickVelocity: 8500
                flickDeceleration: 2100
                pressDelay: 45
                clip: true

                onVisibleChanged: {
                    if (visible && player) player.refreshStorageInfo()
                }

                ColumnLayout {
                    id: settingsCol
                    width: parent.width - 32
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 14

                    // Секция: Аккаунты
                    Text {
                        text: "Аккаунты"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.colTextSecondary
                        Layout.leftMargin: 4
                        Layout.topMargin: 4
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: servicesListCol.implicitHeight + 8
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: servicesListCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            Repeater {
                                model: [
                                    { id: "VK", name: "VKontakte", authed: player ? player.isVkAuthorized : false },
                                    { id: "SoundCloud", name: "SoundCloud", authed: player ? player.isSoundCloudAuthorized : false },
                                    { id: "Yandex", name: "Яндекс Музыка", authed: player ? player.isYandexAuthorized : false },
                                    { id: "YouTube", name: "YouTube Music", authed: player ? player.isYouTubeAuthorized : false }
                                ]

                                delegate: ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 1
                                        color: window.colBorderInner
                                        visible: index > 0
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        SourceBadge { sourceName: modelData.id; badgeSize: 18 }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1

                                            Text {
                                                text: modelData.name
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                color: window.colTextPrimary
                                            }

                                            Text {
                                                text: modelData.authed ? "Подключён" : "Не подключён"
                                                font.pixelSize: 12
                                                color: modelData.authed ? window.colAccentActive : window.colTextSubdued
                                            }
                                        }

                                        Rectangle {
                                            Layout.preferredHeight: 38
                                            Layout.preferredWidth: modelData.authed ? 84 : 84
                                            radius: 19
                                            color: modelData.authed ? Qt.rgba(0.88, 0.33, 0.33, 0.14) : Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.16)
                                            border.color: modelData.authed ? "#E05D5D" : window.colAccentGreen

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.authed ? "Выйти" : "Войти"
                                                font.pixelSize: 12
                                                font.weight: Font.DemiBold
                                                color: modelData.authed ? "#E05D5D" : window.colAccentGreen
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.margins: -5
                                                onClicked: {
                                                    if (modelData.authed) {
                                                        player.logout(modelData.id)
                                                    } else if (modelData.id === "VK") {
                                                        authDialog.openForService("VK")
                                                    } else {
                                                        player.startWebViewAuth(modelData.id)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Секция: Оформление (роли цветов + описания)
                    Text {
                        text: "Оформление"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.colTextSecondary
                        Layout.leftMargin: 4
                        Layout.topMargin: 6
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: themeSettingsCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: themeSettingsCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            Repeater {
                                model: [
                                    {
                                        key: "base",
                                        title: "Основной фон",
                                        desc: "Задний фон всех экранов приложения",
                                        hex: player ? player.themeBaseColor : "#0B0C10",
                                        def: "#0B0C10"
                                    },
                                    {
                                        key: "surface",
                                        title: "Карточки и панели",
                                        desc: "Фон карточек, диалогов и листов",
                                        hex: player ? player.themeSurfaceColor : "#15171E",
                                        def: "#15171E"
                                    },
                                    {
                                        key: "glass",
                                        title: "Стеклянные панели",
                                        desc: "Мини-плеер, нижняя панель, выпадающее меню и кнопки плеера",
                                        hex: player ? player.themeGlassColor : "#181A22",
                                        def: "#181A22"
                                    },
                                    {
                                        key: "accent",
                                        title: "Цвет акцента",
                                        desc: "Переключатели, лайки, играющий трек и индикаторы",
                                        hex: player ? player.themeAccentColor : "#47B881",
                                        def: "#47B881"
                                    }
                                ]

                                delegate: ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 1
                                        color: window.colBorderInner
                                        visible: index > 0
                                    }

                                    Item {
                                        Layout.fillWidth: true
                                        implicitHeight: Math.max(48, colorRowLayout.implicitHeight)

                                        RowLayout {
                                            id: colorRowLayout
                                            anchors.fill: parent
                                            spacing: 12

                                            Rectangle {
                                                Layout.preferredWidth: 30
                                                Layout.preferredHeight: 30
                                                radius: 9
                                                color: modelData.hex
                                                border.color: "#44FFFFFF"
                                                border.width: 1
                                            }

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 2

                                                Text {
                                                    text: modelData.title
                                                    font.pixelSize: 14
                                                    font.weight: Font.Medium
                                                    color: window.colTextPrimary
                                                }

                                                Text {
                                                    text: modelData.desc
                                                    font.pixelSize: 12
                                                    color: window.colTextSecondary
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                }
                                            }

                                            Text {
                                                text: modelData.hex.toUpperCase()
                                                font.pixelSize: 11
                                                color: window.colTextSubdued
                                                font.features: ({ "tnum": 1 })
                                            }

                                            ArgonIcon {
                                                name: "chevron-right"
                                                size: 16
                                                color: window.colTextSubdued
                                            }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: {
                                                colorPickerSheet.currentTargetKey = modelData.key
                                                colorPickerSheet.open(modelData.title, modelData.hex, modelData.def)
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Акцент под цвет источника"
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Подстраивает цвет акцента под активный сервис"
                                        font.pixelSize: 12
                                        color: window.colTextSecondary
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Switch {
                                    checked: player ? player.isSourceReactiveAccent : false
                                    onToggled: if (player) player.setSourceReactiveAccent(checked)
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Фоновое свечение от обложки"
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Мягкое размытие обложки вверху экрана и в плеере"
                                        font.pixelSize: 12
                                        color: window.colTextSecondary
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Switch {
                                    checked: window.isAmbientGlowEnabled
                                    onToggled: if (player) player.setAmbientGlowEnabled(checked)
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 44
                                radius: 12
                                color: resetThemeMa.pressed ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
                                border.color: window.colBorderShell

                                Text {
                                    anchors.centerIn: parent
                                    text: "Вернуть палитру Obsidian Glass"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: window.colTextPrimary
                                }

                                MouseArea {
                                    id: resetThemeMa
                                    anchors.fill: parent
                                    onClicked: {
                                        if (player) {
                                            player.triggerHaptic()
                                            player.resetObsidianThemeDefaults()
                                            window.showToast("Палитра Obsidian Glass восстановлена")
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Обложка по умолчанию
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: defaultCoverCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: defaultCoverCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: "Обложка по умолчанию"
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                    color: window.colTextPrimary
                                }

                                Text {
                                    text: "Показывается, если у трека нет собственной обложки"
                                    font.pixelSize: 12
                                    color: window.colTextSecondary
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    radius: 10
                                    color: window.colBgHighlight
                                    border.color: window.colBorderShell
                                    clip: true

                                    Image {
                                        anchors.fill: parent
                                        source: (player && player.customDefaultCoverUrl) ? player.customDefaultCoverUrl : ""
                                        fillMode: Image.PreserveAspectCrop
                                        cache: false
                                        visible: (player && player.customDefaultCoverUrl !== "") && status === Image.Ready
                                    }

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "disc"
                                        size: 20
                                        color: window.colTextSecondary
                                        visible: !(player && player.customDefaultCoverUrl !== "")
                                    }
                                }

                                Rectangle {
                                    Layout.preferredHeight: 44
                                    Layout.preferredWidth: btnPickRow.implicitWidth + 24
                                    radius: 12
                                    color: window.colAccentActive

                                    RowLayout {
                                        id: btnPickRow
                                        anchors.centerIn: parent
                                        spacing: 6

                                        ArgonIcon {
                                            name: "image"
                                            size: 15
                                            color: window.contrastOn(window.colAccentActive)
                                        }

                                        Text {
                                            text: "Выбрать"
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            color: window.contrastOn(window.colAccentActive)
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -2
                                        onClicked: {
                                            if (player) {
                                                player.triggerHaptic()
                                                player.pickCustomDefaultCover()
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.preferredHeight: 44
                                    Layout.preferredWidth: btnResetRow.implicitWidth + 20
                                    radius: 12
                                    color: Qt.rgba(1, 1, 1, 0.06)
                                    border.color: window.colBorderShell
                                    visible: player ? (player.customDefaultCoverUrl !== "") : false

                                    RowLayout {
                                        id: btnResetRow
                                        anchors.centerIn: parent
                                        spacing: 6

                                        ArgonIcon {
                                            name: "trash"
                                            size: 14
                                            color: window.colTextSecondary
                                        }

                                        Text {
                                            text: "Сбросить"
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                            color: window.colTextSecondary
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -2
                                        onClicked: {
                                            if (player) {
                                                player.triggerHaptic()
                                                player.resetCustomDefaultCover()
                                            }
                                        }
                                    }
                                }

                                Item { Layout.fillWidth: true }
                            }
                        }
                    }

                    // Секция: Воспроизведение (без эквалайзера)
                    Text {
                        text: "Воспроизведение"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.colTextSecondary
                        Layout.leftMargin: 4
                        Layout.topMargin: 6
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: audioSettingsCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: audioSettingsCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Кроссфейд"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary }
                                    Text { text: player.isCrossfade ? ("Плавный переход • " + player.crossfadeDuration + " сек") : "Выключен"; font.pixelSize: 12; color: window.colTextSecondary }
                                }

                                Switch {
                                    checked: player.isCrossfade
                                    onToggled: player.setCrossfade(checked)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                visible: player.isCrossfade
                                spacing: 8

                                Text { text: "1 с"; font.pixelSize: 11; color: window.colTextSubdued }

                                Slider {
                                    Layout.fillWidth: true
                                    from: 1
                                    to: 10
                                    stepSize: 1
                                    value: player.crossfadeDuration
                                    onMoved: player.setCrossfadeDuration(Math.round(value))
                                }

                                Text { text: "10 с"; font.pixelSize: 11; color: window.colTextSubdued }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Выравнивание громкости"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary }
                                    Text {
                                        text: "Сглаживает разницу громкости между треками"
                                        font.pixelSize: 12
                                        color: window.colTextSecondary
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Switch {
                                    checked: player.isNormalizationEnabled
                                    onToggled: player.setNormalizationEnabled(checked)
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Тактильный отклик"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary }
                                    Text { text: "Лёгкая вибрация при нажатиях"; font.pixelSize: 12; color: window.colTextSecondary }
                                }

                                Switch {
                                    checked: player.isHapticEnabled
                                    onToggled: {
                                        player.setHapticEnabled(checked)
                                        if (checked) player.triggerHaptic()
                                    }
                                }
                            }
                        }
                    }

                    // Секция: Память и кэш
                    Text {
                        text: "Память и кэш"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.colTextSecondary
                        Layout.leftMargin: 4
                        Layout.topMargin: 6
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: storageOverviewCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: storageOverviewCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    radius: 10
                                    color: window.colAccentActiveDim

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "hard-drive"
                                        size: 16
                                        color: window.colAccentActive
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Память устройства"
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Свободно " + player.availableDiskSpaceFormatted + " из " + player.totalDiskSpaceFormatted
                                        font.pixelSize: 12
                                        color: window.colTextSecondary
                                    }
                                }

                                Item {
                                    Layout.preferredWidth: 48
                                    Layout.preferredHeight: 48

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 34
                                        height: 34
                                        radius: 17
                                        color: Qt.rgba(1, 1, 1, 0.06)
                                        border.color: window.colBorderShell

                                        ArgonIcon {
                                            anchors.centerIn: parent
                                            name: "refresh"
                                            size: 14
                                            color: window.colTextSecondary

                                            RotationAnimation on rotation {
                                                id: storageSpinAnim
                                                running: false
                                                from: 0
                                                to: 360
                                                duration: 480
                                                loops: 1
                                            }
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            storageSpinAnim.restart()
                                            player.refreshStorageInfo()
                                            window.showToast("Данные хранилища обновлены")
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Занято"; font.pixelSize: 12; color: window.colTextSecondary }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: player.storageUsagePercent.toFixed(1) + "%"
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        color: player.storageUsagePercent > 90 ? "#E05D5D" : (player.storageUsagePercent > 75 ? "#F2994A" : window.colAccentActive)
                                        font.features: ({ "tnum": 1 })
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 6
                                    radius: 3
                                    color: "#1FFFFFFF"

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 3
                                        color: player.storageUsagePercent > 90 ? "#E05D5D" : (player.storageUsagePercent > 75 ? "#F2994A" : window.colAccentActive)

                                        transform: Scale {
                                            origin.x: 0
                                            xScale: Math.max(0.02, Math.min(1.0, Math.max(0.0, player.storageUsagePercent / 100.0)))
                                            Behavior on xScale {
                                                NumberAnimation { duration: 280; easing.type: Easing.OutCubic }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Кэш обложек
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: coversCacheCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: coversCacheCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    radius: 10
                                    color: window.colAccentActiveDim

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "image"
                                        size: 16
                                        color: window.colAccentActive
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text { text: "Кэш обложек"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary }
                                    Text { text: "Занято: " + player.coversCacheSizeMb.toFixed(1) + " МБ"; font.pixelSize: 12; color: window.colTextSecondary }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Лимит"; font.pixelSize: 12; color: window.colTextSecondary }
                                    Item { Layout.fillWidth: true }
                                    Text { text: Math.round(coversLimitSlider.value) + " МБ"; font.pixelSize: 12; font.weight: Font.Medium; color: window.colAccentActive }
                                }

                                Slider {
                                    id: coversLimitSlider
                                    Layout.fillWidth: true
                                    from: 20
                                    to: 200
                                    stepSize: 10
                                    value: player.coversCacheLimitMb > 0 ? player.coversCacheLimitMb : 50
                                    onMoved: player.setCoversCacheLimitMb(Math.round(value))
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 44
                                radius: 12
                                color: clearCoversMa.pressed ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
                                border.color: window.colBorderShell

                                Text {
                                    anchors.centerIn: parent
                                    text: "Очистить обложки"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: window.colTextPrimary
                                }

                                MouseArea {
                                    id: clearCoversMa
                                    anchors.fill: parent
                                    onClicked: {
                                        player.clearCoversCache()
                                        window.showToast("Кэш обложек очищен")
                                    }
                                }
                            }
                        }
                    }

                    // Кэш треков
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: audioCacheCol.implicitHeight + 28
                        radius: 18
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: audioCacheCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    radius: 10
                                    color: player.isAudioCacheEnabled ? window.colAccentActiveDim : window.colBgHighlight

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "music"
                                        size: 16
                                        color: player.isAudioCacheEnabled ? window.colAccentActive : window.colTextSecondary
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text { text: "Кэш треков"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary }
                                    Text { text: "Занято: " + player.audioCacheSizeMb.toFixed(1) + " МБ"; font.pixelSize: 12; color: window.colTextSecondary }
                                }

                                Switch {
                                    checked: player.isAudioCacheEnabled
                                    onToggled: player.setAudioCacheEnabled(checked)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: player.isAudioCacheEnabled
                                spacing: 6

                                Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Лимит"; font.pixelSize: 12; color: window.colTextSecondary }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: audioLimitSlider.value >= 1024
                                              ? ((audioLimitSlider.value / 1024).toFixed(1) + " ГБ")
                                              : (Math.round(audioLimitSlider.value) + " МБ")
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        color: window.colAccentActive
                                    }
                                }

                                Slider {
                                    id: audioLimitSlider
                                    Layout.fillWidth: true
                                    from: 100
                                    to: 2000
                                    stepSize: 50
                                    value: player.audioCacheLimitMb > 0 ? player.audioCacheLimitMb : 300
                                    onMoved: player.setAudioCacheLimitMb(Math.round(value))
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 44
                                radius: 12
                                color: clearAudioMa.pressed ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
                                border.color: window.colBorderShell

                                Text {
                                    anchors.centerIn: parent
                                    text: "Очистить треки"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: window.colTextPrimary
                                }

                                MouseArea {
                                    id: clearAudioMa
                                    anchors.fill: parent
                                    onClicked: {
                                        player.clearAudioCache()
                                        window.showToast("Кэш треков очищен")
                                    }
                                }
                            }
                        }
                    }

                    // Диагностика
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 52
                        radius: 16
                        color: logsRowMa.pressed ? Qt.rgba(1, 1, 1, 0.08) : window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10

                            ArgonIcon { name: "terminal"; size: 17; color: window.colTextSecondary }
                            Text { text: "Журнал приложения"; font.pixelSize: 14; font.weight: Font.Medium; color: window.colTextPrimary; Layout.fillWidth: true }
                            ArgonIcon { name: "chevron-right"; size: 16; color: window.colTextSubdued }
                        }

                        MouseArea {
                            id: logsRowMa
                            anchors.fill: parent
                            onClicked: logsDialog.open()
                        }
                    }
                }
            }
        }

        // Нижняя вуаль-градиент под плавающим стеклом для чистоты чтения списка
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: (miniPlayerBar.visible && !miniPlayerBar.isDismissed) ? 184 : 112
            z: 20
            gradient: Gradient {
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.38; color: Qt.rgba(window.colBgBase.r, window.colBgBase.g, window.colBgBase.b, 0.76) }
                GradientStop { position: 1.0; color: Qt.rgba(window.colBgBase.r, window.colBgBase.g, window.colBgBase.b, 0.96) }
            }
        }

        // ---------------------------------------------------------------------
        // ПЛАВАЮЩИЙ СТЕКЛЯННЫЙ МИНИ-ПЛЕЕР
        // ---------------------------------------------------------------------
        Rectangle {
            id: miniPlayerBar
            anchors.bottom: bottomDockRow.top
            anchors.bottomMargin: 10
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            height: 60
            radius: 18
            color: window.colGlass
            border.color: window.colBorderGlass
            border.width: 1
            clip: true
            z: 25

            property real dragOffsetY: 0
            property real animOpacity: 1.0
            property bool isDismissed: false
            property bool isDragging: false
            property real startSceneY: 0
            property real pressStartTime: 0

            visible: !isDismissed
            opacity: isDismissed ? 0.0 : animOpacity

            transform: Translate {
                y: miniPlayerBar.dragOffsetY
            }

            ParallelAnimation {
                id: dismissAnim
                running: false
                NumberAnimation { target: miniPlayerBar; property: "dragOffsetY"; to: miniPlayerBar.height + 36; duration: 220; easing.type: Easing.OutQuad }
                NumberAnimation { target: miniPlayerBar; property: "animOpacity"; to: 0.0; duration: 200; easing.type: Easing.OutQuad }
                onFinished: {
                    if (player && typeof player.stop === "function") player.stop()
                    else if (player) player.pause()
                    miniPlayerBar.isDismissed = true
                    miniPlayerBar.dragOffsetY = 0
                    miniPlayerBar.animOpacity = 1.0
                    miniPlayerBar.isDragging = false
                }
            }

            ParallelAnimation {
                id: bounceBackAnim
                running: false
                NumberAnimation { target: miniPlayerBar; property: "dragOffsetY"; to: 0; duration: 240; easing.type: Easing.OutBack; easing.overshoot: 1.2 }
                NumberAnimation { target: miniPlayerBar; property: "animOpacity"; to: 1.0; duration: 180; easing.type: Easing.OutQuad }
                onFinished: miniPlayerBar.isDragging = false
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 4
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 42
                    radius: 10
                    color: window.colBgHighlight
                    border.color: window.colBorderShell
                    clip: true

                    Image {
                        id: miniCoverImg
                        anchors.fill: parent
                        source: player.currentCoverUrl
                        sourceSize: Qt.size(100, 100)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        visible: player.currentCoverUrl !== "" && status === Image.Ready
                    }

                    ArgonIcon {
                        anchors.centerIn: parent
                        visible: !miniCoverImg.visible
                        name: "disc"
                        size: 18
                        color: "#4B5060"
                    }

                    SourceBadge {
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        anchors.margins: 2
                        sourceName: player.currentTrackSource
                        badgeSize: 10
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: player.currentTitle !== "" ? player.currentTitle : "Не играет"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.colTextPrimary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: player.currentArtist !== "" ? player.currentArtist : "Нажмите, чтобы открыть плеер"
                        font.pixelSize: 11
                        color: window.colTextSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                // Лайк (48x48 hit target)
                Item {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 48

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: player.isCurrentFavorite ? "heart-fill" : "heart"
                        size: 18
                        color: player.isCurrentFavorite ? window.colAccentActive : window.colTextSecondary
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

                // Play / Pause (монохромный Obsidian Glass)
                Item {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 48

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: player.isPlaying ? "pause" : "play"
                        size: 19
                        color: window.colTextPrimary
                    }

                    MouseArea {
                        anchors.centerIn: parent
                        width: 48
                        height: 48
                        onClicked: {
                            player.triggerHaptic()
                            player.togglePlay()
                        }
                    }
                }

                // Следующий трек
                Item {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 48

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "next"
                        size: 18
                        color: window.colTextPrimary
                    }

                    MouseArea {
                        anchors.centerIn: parent
                        width: 48
                        height: 48
                        onClicked: {
                            player.triggerHaptic()
                            player.nextTrack()
                        }
                    }
                }
            }

            // Тонкая нижняя полоса прогресса внутри мини-плеера
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.rightMargin: 12
                height: 2
                radius: 1
                color: "#1AFFFFFF"

                Rectangle {
                    anchors.fill: parent
                    radius: 1
                    color: window.colTextPrimary

                    transform: Scale {
                        origin.x: 0
                        xScale: Math.max(0.0, Math.min(1.0, player.durationMs > 0 ? (player.positionMs / player.durationMs) : 0.0))
                    }
                }
            }

            // Свайп вниз для закрытия / тап для открытия плеера
            MouseArea {
                id: miniPlayerGestureArea
                anchors.fill: parent
                anchors.rightMargin: 146
                preventStealing: true

                onPressed: function(mouse) {
                    dismissAnim.stop()
                    bounceBackAnim.stop()
                    miniPlayerBar.startSceneY = mapToItem(null, mouse.x, mouse.y).y
                    miniPlayerBar.pressStartTime = Date.now()
                    miniPlayerBar.isDragging = false
                }

                onPositionChanged: function(mouse) {
                    if (!pressed) return
                    var currentSceneY = mapToItem(null, mouse.x, mouse.y).y
                    var deltaY = currentSceneY - miniPlayerBar.startSceneY
                    if (Math.abs(deltaY) > 5) miniPlayerBar.isDragging = true
                    if (deltaY > 0) {
                        miniPlayerBar.dragOffsetY = deltaY
                        miniPlayerBar.animOpacity = Math.max(0.2, 1.0 - (deltaY / (miniPlayerBar.height * 2.0)))
                    } else {
                        miniPlayerBar.dragOffsetY = deltaY * 0.2
                        miniPlayerBar.animOpacity = 1.0
                    }
                }

                onReleased: function(mouse) {
                    var currentSceneY = mapToItem(null, mouse.x, mouse.y).y
                    var deltaY = currentSceneY - miniPlayerBar.startSceneY
                    var duration = Date.now() - miniPlayerBar.pressStartTime
                    var threshold = miniPlayerBar.height * 0.45

                    if (miniPlayerBar.dragOffsetY > threshold) {
                        player.triggerHaptic()
                        dismissAnim.start()
                    } else {
                        bounceBackAnim.start()
                        if (!miniPlayerBar.isDragging && Math.abs(deltaY) < 10 && duration < 500) {
                            nowPlayingSheet.open()
                        }
                    }
                }

                onCanceled: {
                    var threshold = miniPlayerBar.height * 0.45
                    if (miniPlayerBar.dragOffsetY > threshold) {
                        player.triggerHaptic()
                        dismissAnim.start()
                    } else {
                        bounceBackAnim.start()
                    }
                }
            }
        }

        Connections {
            target: player
            function onIsPlayingChanged() {
                if (player && player.isPlaying) {
                    miniPlayerBar.isDismissed = false
                    miniPlayerBar.dragOffsetY = 0
                    miniPlayerBar.animOpacity = 1.0
                }
            }
            function onCurrentTitleChanged() {
                if (player && player.currentTitle !== "") {
                    miniPlayerBar.isDismissed = false
                    miniPlayerBar.dragOffsetY = 0
                    miniPlayerBar.animOpacity = 1.0
                }
            }
        }

        // ---------------------------------------------------------------------
        // НИЖНЯЯ ПЛАВАЮЩАЯ НАВИГАЦИЯ: 4 иконки в капсуле + отдельный круг Настроек
        // (БЕЗ подписей)
        // ---------------------------------------------------------------------
        RowLayout {
            id: bottomDockRow
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 14
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            height: 56
            spacing: 10
            z: 25

            // Основная капсула (Главная, Поиск, Shazam, Медиатека) с жидким ползунком
            Rectangle {
                id: navCapsule
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                radius: 28
                color: window.colGlass
                border.color: window.colBorderGlass
                border.width: 1
                clip: true

                Item {
                    id: navTrack
                    anchors.fill: parent
                    anchors.margins: 4

                    readonly property real slotW: width / 4
                    readonly property real targetSlot: window.currentTab < 4 ? window.currentTab : 3.35
                    property real headX: targetSlot * slotW
                    property real tailX: targetSlot * slotW
                    readonly property real spread: Math.abs(headX - tailX)

                    Behavior on headX {
                        NumberAnimation { duration: 250; easing.type: Easing.OutBack; easing.overshoot: 0.85 }
                    }
                    Behavior on tailX {
                        NumberAnimation { duration: 360; easing.type: Easing.InOutCubic }
                    }

                    // Единый слой жидкого (gooey) индикатора — только GPU Translate/Scale/opacity
                    Item {
                        id: liquidIndicator
                        anchors.fill: parent
                        opacity: window.currentTab < 4 ? 0.18 : 0.0
                        visible: opacity > 0.005
                        layer.enabled: navTrack.spread > 0.5

                        Behavior on opacity {
                            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                        }

                        // Головная капля
                        Rectangle {
                            width: navTrack.slotW
                            height: navTrack.height
                            radius: height / 2
                            color: "#FFFFFF"
                            transform: [
                                Scale {
                                    origin.x: navTrack.slotW / 2
                                    origin.y: navTrack.height / 2
                                    xScale: 1.0 + Math.min(0.18, (navTrack.spread / Math.max(1, navTrack.slotW)) * 0.16)
                                    yScale: 1.0 - Math.min(0.12, (navTrack.spread / Math.max(1, navTrack.slotW)) * 0.10)
                                },
                                Translate { x: navTrack.headX }
                            ]
                        }

                        // Вязкая перемычка (сужается по высоте при растяжении)
                        Rectangle {
                            width: navTrack.slotW
                            height: navTrack.height
                            radius: height / 2
                            color: "#FFFFFF"
                            visible: navTrack.spread > 0.5
                            transform: [
                                Scale {
                                    origin.x: navTrack.slotW / 2
                                    origin.y: navTrack.height / 2
                                    xScale: 1.0 + (navTrack.spread / Math.max(1, navTrack.slotW)) * 0.88
                                    yScale: Math.max(0.64, 1.0 - (navTrack.spread / Math.max(1, navTrack.slotW * 2.0)) * 0.36)
                                },
                                Translate { x: (navTrack.headX + navTrack.tailX) * 0.5 }
                            ]
                        }

                        // Отстающий хвост
                        Rectangle {
                            width: navTrack.slotW
                            height: navTrack.height
                            radius: height / 2
                            color: "#FFFFFF"
                            visible: navTrack.spread > 0.5
                            transform: [
                                Scale {
                                    origin.x: navTrack.slotW / 2
                                    origin.y: navTrack.height / 2
                                    xScale: 1.0 + Math.min(0.14, (navTrack.spread / Math.max(1, navTrack.slotW)) * 0.12)
                                    yScale: Math.max(0.78, 1.0 - (navTrack.spread / Math.max(1, navTrack.slotW * 2.2)) * 0.22)
                                },
                                Translate { x: navTrack.tailX }
                            ]
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: [
                                { tab: 0, icon: "home" },
                                { tab: 1, icon: "search" },
                                { tab: 2, icon: "radar" },
                                { tab: 3, icon: "library" }
                            ]

                            delegate: Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                readonly property bool isActive: window.currentTab === modelData.tab

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: modelData.icon
                                    size: modelData.icon === "radar" ? 22 : 21
                                    color: isActive ? window.colTextPrimary : window.colTextSecondary
                                    scale: isActive ? 1.08 : 1.0

                                    Behavior on scale {
                                        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        player.triggerHaptic()
                                        if (modelData.tab === 1) window.activateSearchTab()
                                        else window.currentTab = modelData.tab
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Отдельный стеклянный круг «Настройки» (без подписи)
            Rectangle {
                Layout.preferredWidth: 56
                Layout.preferredHeight: 56
                radius: 28
                color: window.currentTab === 4 ? window.colTextPrimary : window.colGlass
                border.color: window.currentTab === 4 ? window.colTextPrimary : window.colBorderGlass
                border.width: 1
                scale: settingsFabMa.pressed ? 0.94 : 1.0

                Behavior on scale {
                    NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
                }

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "settings"
                    size: 21
                    color: window.currentTab === 4 ? "#0B0C10" : window.colTextPrimary
                }

                MouseArea {
                    id: settingsFabMa
                    anchors.fill: parent
                    onClicked: {
                        player.triggerHaptic()
                        window.currentTab = 4
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // ВЫПАДАЮЩЕЕ МЕНЮ ИСТОЧНИКОВ (Стеклянная карточка)
    // -------------------------------------------------------------------------
    Popup {
        id: sourceDropdownMenu
        x: window.width - width - 16
        y: 56
        width: 204
        padding: 6
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            color: window.colGlassStrong
            radius: 16
            border.color: window.colBorderGlass
            border.width: 1
        }

        ColumnLayout {
            width: parent.width
            spacing: 2

            Repeater {
                model: [
                    { id: "All", name: "Все источники" },
                    { id: "VK", name: "VKontakte" },
                    { id: "SoundCloud", name: "SoundCloud" },
                    { id: "Yandex", name: "Яндекс Музыка" },
                    { id: "YouTube", name: "YouTube Music" },
                    { id: "Offline", name: "Скачанные" }
                ]

                delegate: Rectangle {
                    readonly property bool isSelected: (window.currentTab === 0 ? window.activeSourceFilter : player.searchSource) === modelData.id
                    Layout.fillWidth: true
                    height: 44
                    radius: 10
                    color: itemMouse.pressed ? Qt.rgba(1, 1, 1, 0.10) : (isSelected ? Qt.rgba(1, 1, 1, 0.06) : "transparent")

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        SourceBadge {
                            sourceName: modelData.id
                            badgeSize: 16
                        }

                        Text {
                            text: modelData.name
                            font.pixelSize: 13
                            font.weight: isSelected ? Font.DemiBold : Font.Normal
                            color: isSelected ? window.colAccentActive : window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        ArgonIcon {
                            name: "check"
                            size: 14
                            color: window.colAccentActive
                            visible: isSelected
                        }
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        onClicked: {
                            if (window.currentTab === 0) {
                                window.activeSourceFilter = modelData.id
                                player.switchSource(modelData.id)
                                window.showToast("Источник: " + modelData.name)
                            } else {
                                player.searchSource = modelData.id
                                window.showToast("Поиск: " + modelData.name)
                                if (searchTextInput.text.trim() !== "") {
                                    player.search(searchTextInput.text.trim())
                                }
                            }
                            sourceDropdownMenu.close()
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // КОНТЕКСТНОЕ МЕНЮ ТРЕКА
    // -------------------------------------------------------------------------
    TrackActionSheet {
        id: trackActionSheet

        onPlayRequested: function(index, recIdx) {
            if (recIdx >= 0) player.playRecommendedTrackAt(recIdx)
            else if (index >= 0) player.playTrackAtIndex(index)
            else player.play()
        }
        onFavoriteToggled: function(index, recIdx, isLibrary) {
            if (recIdx >= 0) player.toggleRecommendedFavorite(recIdx)
            else if (index >= 0) {
                if (isLibrary) player.removeTrackFromFavorites(index)
                else player.addTrackToFavorites(index)
            } else player.toggleCurrentFavorite()
        }
        onWaveRequested: function(index, recIdx) {
            if (recIdx >= 0) player.startRecommendedTrackRadio(recIdx)
            else if (index >= 0) player.startTrackRadio(index)
            else player.startCurrentTrackRadio()
        }
        onDownloadRequested: function(index, recIdx) {
            if (recIdx >= 0) player.downloadRecommendedTrack(recIdx)
            else if (index >= 0) player.downloadTrack(index)
            else player.downloadCurrentTrack()
        }
        onQueueToggled: function(index, recIdx) {
            if (recIdx >= 0) {
                player.addRecommendedTrackToQueue(recIdx)
                window.showToast("Добавлено в очередь")
            } else if (index >= 0) {
                if (player.isTrackInQueue(index)) {
                    player.removeTrackFromQueue(index)
                    window.showToast("Удалено из очереди")
                } else {
                    player.addTrackToQueue(index)
                    window.showToast("Добавлено в очередь")
                }
            } else {
                player.addTrackToQueue(-1)
                window.showToast("Добавлено в очередь")
            }
        }
        onAddToPlaylistRequested: function(index, recIdx) {
            window.selectedTrackIndex = index
            window.selectedRecIndex = recIdx
            addToPlaylistDialog.open()
        }
        onGoToAlbumRequested: function(index, recIdx, title, artist, source) {
            var src = source && source !== "" ? source : ((index >= 0) ? player.getTrackSource(index) : player.currentTrackSource)
            player.openAlbum(title, artist, src)
            subScreen.previousViewMode = ""
            subScreen.customTracksList = []
            subScreen.title = title
            subScreen.subtitle = artist + " • " + window.getSourceName(src)
            subScreen.viewMode = "tracks"
            subScreen.isOpen = true
        }
    }

    // -------------------------------------------------------------------------
    // ДИАЛОГ: СОЗДАНИЕ ПЛЕЙЛИСТА
    // -------------------------------------------------------------------------
    Dialog {
        id: createPlaylistDialog
        x: parent ? ((parent.width - width) / 2) : 0
        y: parent ? ((parent.height - height) / 2) : 0
        width: parent ? Math.min(parent.width * 0.86, 340) : 320
        height: crPlCol.implicitHeight + 36
        padding: 0
        z: 5000
        modal: true
        focus: true

        background: Rectangle {
            color: window.colBgSurfaceElevated
            radius: 20
            border.color: window.colBorderGlass
        }

        ColumnLayout {
            id: crPlCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14

            Text {
                text: "Новый плейлист"
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: window.colTextPrimary
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                radius: 12
                color: Qt.rgba(1, 1, 1, 0.06)
                border.color: window.colBorderShell

                TextField {
                    id: newPlInput
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    placeholderText: "Название плейлиста"
                    placeholderTextColor: window.colTextSubdued
                    color: window.colTextPrimary
                    font.pixelSize: 14
                    background: Item {}
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    radius: 12
                    color: Qt.rgba(1, 1, 1, 0.06)

                    Text {
                        anchors.centerIn: parent
                        text: "Отмена"
                        font.pixelSize: 13
                        color: window.colTextSecondary
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: createPlaylistDialog.close()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    radius: 12
                    color: window.colAccentActive

                    Text {
                        anchors.centerIn: parent
                        text: "Создать"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: window.contrastOn(window.colAccentActive)
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (newPlInput.text.trim() !== "") {
                                player.createPlaylist(newPlInput.text.trim())
                                newPlInput.text = ""
                                createPlaylistDialog.close()
                            }
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // ДИАЛОГ: ДОБАВИТЬ В ПЛЕЙЛИСТ
    // -------------------------------------------------------------------------
    Dialog {
        id: addToPlaylistDialog
        x: parent ? ((parent.width - width) / 2) : 0
        y: parent ? ((parent.height - height) / 2) : 0
        width: parent ? Math.min(parent.width * 0.86, 340) : 320
        height: addPlCol.implicitHeight + 36
        padding: 0
        z: 5000
        modal: true
        focus: true

        background: Rectangle {
            color: window.colBgSurfaceElevated
            radius: 20
            border.color: window.colBorderGlass
        }

        ColumnLayout {
            id: addPlCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Text {
                text: "Добавить в плейлист"
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: window.colTextPrimary
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(220, count * 48)
                model: player.customPlaylists
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                synchronousDrag: true
                maximumFlickVelocity: 8500
                flickDeceleration: 2100

                delegate: Rectangle {
                    width: parent.width
                    height: 46
                    radius: 10
                    color: plItemM.pressed ? Qt.rgba(1, 1, 1, 0.08) : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        spacing: 10
                        ArgonIcon { name: "queue"; size: 15; color: window.colAccentActive }
                        Text { text: modelData; font.pixelSize: 14; color: window.colTextPrimary; Layout.fillWidth: true; elide: Text.ElideRight }
                    }

                    MouseArea {
                        id: plItemM
                        anchors.fill: parent
                        onClicked: {
                            if (window.selectedRecIndex >= 0) player.addRecommendedTrackToPlaylist(modelData, window.selectedRecIndex)
                            else player.addTrackToPlaylist(modelData, window.selectedTrackIndex)
                            addToPlaylistDialog.close()
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                radius: 12
                color: Qt.rgba(1, 1, 1, 0.06)

                Text {
                    anchors.centerIn: parent
                    text: "Закрыть"
                    font.pixelSize: 13
                    color: window.colTextSecondary
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: addToPlaylistDialog.close()
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // ЛИСТЫ И ДИАЛОГИ
    // -------------------------------------------------------------------------
    NowPlayingSheet {
        id: nowPlayingSheet
        onOpened: {
            miniPlayerBar.isDismissed = false
            miniPlayerBar.dragOffsetY = 0
            miniPlayerBar.animOpacity = 1.0
        }
        onOpenEqualizer: {
            equalizerSheet.z = 5000
            equalizerSheet.open()
        }
        onOpenMoreActions: {
            trackActionSheet.trackIndex = -1
            trackActionSheet.recIndex = -1
            trackActionSheet.trackTitle = player.currentTitle
            trackActionSheet.trackArtist = player.currentArtist
            trackActionSheet.trackSource = player.currentTrackSource
            trackActionSheet.isLibrary = player.isCurrentFavorite
            trackActionSheet.z = 5000
            trackActionSheet.open()
        }
        onOpenArtistSearch: function(artist) {
            nowPlayingSheet.close()
            player.searchSource = "All"
            window.activateSearchTab(artist)
        }
    }

    SortSheet {
        id: sortSheet
        onSortSelected: function(mode, label) {
            subScreen.sortLabel = label
            player.sortTracks(mode)
            window.showToast("Отсортировано: " + label)
        }
    }

    EqualizerSheet {
        id: equalizerSheet
    }

    NetworkPlaylistModal {
        id: networkPlaylistModal
        onImportRequested: function(url) {
            var trimmed = (url || "").trim()
            if (trimmed === "") return
            searchTextInput.text = trimmed
            if (subScreen.isOpen) subScreen.isOpen = false
            window.currentTab = 1
            player.importNetworkPlaylist(trimmed)
            window.showToast("Импорт: " + trimmed)
        }
    }

    Toast {
        id: toastItem
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: (miniPlayerBar.visible && !miniPlayerBar.isDismissed) ? 152 : 84
    }

    AuthDialog {
        id: authDialog
    }

    Loader {
        id: authWebViewLoader
        anchors.fill: parent
        active: player.isWebViewAuthOpen
        source: "AuthWebViewSheet.qml"
        z: 200
    }

    LogsDialog {
        id: logsDialog
    }

    OnboardingScreen {
        id: onboardingScreen
        anchors.fill: parent
        z: 150
        visible: opacity > 0
        opacity: (player && !player.isOnboardingCompleted) ? 1.0 : 0.0

        Behavior on opacity {
            NumberAnimation { duration: 300; easing.type: Easing.OutCubic }
        }

        onAuthRequested: function(service) {
            authDialog.openForService(service)
        }
    }

    FileDialog {
        id: customCoverFileDialog
        title: "Выберите изображение обложки"
        nameFilters: ["Изображения (*.png *.jpg *.jpeg *.webp)"]
        onAccepted: {
            if (player) player.setCustomDefaultCoverUrlFromQml(selectedFile.toString())
        }
    }

    Connections {
        target: player
        function onAuthDialogOpenChanged(open) {
            if (open) authDialog.open()
            else authDialog.close()
        }
        function onOpenCustomCoverPickerRequested() {
            customCoverFileDialog.open()
        }
        function onStatusMessageChanged(msg) {
            if (msg && msg !== "") {
                if (msg.indexOf("[VK] Проверка") === 0 ||
                    msg.indexOf("[YouTube] Сессия") === 0 ||
                    msg.indexOf("[SoundCloud] Проверка") === 0) {
                    return
                }
                window.showToast(msg)
            }
        }
    }

    // Выбор цвета для 4 ролей темы Obsidian Glass
    ColorPickerSheet {
        id: colorPickerSheet
        anchors.fill: parent
        z: 5000

        property string currentTargetKey: "accent"

        onColorAccepted: function(hexColor) {
            if (currentTargetKey === "base") {
                player.setThemeBaseColor(hexColor)
                window.showToast("Основной фон: " + hexColor)
            } else if (currentTargetKey === "surface") {
                player.setThemeSurfaceColor(hexColor)
                window.showToast("Карточки и панели: " + hexColor)
            } else if (currentTargetKey === "glass") {
                player.setThemeGlassColor(hexColor)
                window.showToast("Стеклянные панели: " + hexColor)
            } else if (currentTargetKey === "accent") {
                player.setThemeAccentColor(hexColor)
                window.showToast("Цвет акцента: " + hexColor)
            }
        }
    }
}
