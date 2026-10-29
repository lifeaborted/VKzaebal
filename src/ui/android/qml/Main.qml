import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    visible: true
    width: 420
    height: 750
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
            player.setActiveTab(0)
            return
        }
        player.minimizeApp()
    }

    // -------------------------------------------------------------------------
    // Состояние приложения и дизайн-токены (Argon Studio Emerald)
    // -------------------------------------------------------------------------
    property int currentTab: 0 // 0: Главная, 1: Поиск, 2: Распознавание, 3: Медиатека, 4: Настройки
    property string activeSourceFilter: (player && player.currentSource && player.currentSource !== "") ? player.currentSource : "All"
    property string libraryFilter: "all" // all, custom, saved

    function activateSearchTab(initialText) {
        window.currentTab = 1
        if (subScreen.isOpen) subScreen.isOpen = false
        if (initialText !== undefined && initialText !== null && initialText !== "") {
            searchTextInput.text = initialText
            player.search(initialText)
        } else {
            searchTextInput.forceActiveFocus()
            Qt.inputMethod.show()
        }
    }

    onActiveSourceFilterChanged: {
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
        if (subScreen.isOpen) subScreen.isOpen = false
        if (currentTab === 1) {
            searchTextInput.forceActiveFocus()
            Qt.inputMethod.show()
        }
        if (currentTab === 4 && player) {
            player.refreshStorageInfo()
        }
    }

    property int selectedTrackIndex: -1
    property string selectedTrackTitle: ""
    property string selectedTrackArtist: ""
    property bool selectedTrackIsLibrary: false

    property var recommendedAlbums: [
        // VK
        { id: "alb-vk-1", title: "БОЖЕ, ХРАНИ КЬЮТ-РОК", artist: "Дора", source: "VK", color: "#2B1A28", coverUrl: "qrc:/ui/android/assets/covers/dora-cute-rock.jpg" },
        { id: "alb-vk-2", title: "Самый пьяный округ", artist: "MACAN", source: "VK", color: "#221A30", coverUrl: "qrc:/ui/android/assets/covers/macan-district.jpg" },
        { id: "alb-vk-3", title: "VK Музыка: Топ 100", artist: "VK Музыка", source: "VK", color: "#1B2A3D", coverUrl: "qrc:/ui/android/assets/covers/vk-top-100.jpg" },
        // SoundCloud
        { id: "alb-sc-1", title: "PHUNERAL", artist: "PHARAOH", source: "SoundCloud", color: "#2B1A40", coverUrl: "qrc:/ui/android/assets/covers/pharaoh-phuneral.jpg" },
        { id: "alb-sc-2", title: "Close Eyes (Wave)", artist: "DVRST", source: "SoundCloud", color: "#3D1A00", coverUrl: "qrc:/ui/android/assets/covers/dvrst-close-eyes.jpg" },
        { id: "alb-sc-3", title: "Underground Phonk", artist: "Ghostface Playa", source: "SoundCloud", color: "#351528", coverUrl: "qrc:/ui/android/assets/covers/ghostface-why-not.jpg" },
        // Yandex
        { id: "alb-ya-1", title: "WILD EA$T", artist: "SALUKI", source: "Yandex", color: "#3A2016", coverUrl: "qrc:/ui/android/assets/covers/saluki-wildeast.jpg" },
        { id: "alb-ya-2", title: "Чарт Яндекс Музыки", artist: "Anna Asti", source: "Yandex", color: "#3D120B", coverUrl: "qrc:/ui/android/assets/covers/anna-asti-bars.jpg" },
        { id: "alb-ya-3", title: "Громкие новинки", artist: "JONY", source: "Yandex", color: "#2C1E38", coverUrl: "qrc:/ui/android/assets/covers/jony-kometa.jpg" },
        // YouTube
        { id: "alb-yt-1", title: "YAMAKASI", artist: "Miyagi & Эндшпиль", source: "YouTube", color: "#1A2536", coverUrl: "qrc:/ui/android/assets/covers/miyagi-yamakasi.jpg" },
        { id: "alb-yt-2", title: "Evolve", artist: "Imagine Dragons", source: "YouTube", color: "#1F2B1F", coverUrl: "qrc:/ui/android/assets/covers/imagine-dragons-believer.jpg" },
        { id: "alb-yt-3", title: "After Hours", artist: "The Weeknd", source: "YouTube", color: "#381010", coverUrl: "qrc:/ui/android/assets/covers/weeknd-blinding-lights.jpg" }
    ]

    function getFilteredAlbums() {
        if (!window.activeSourceFilter || window.activeSourceFilter === "All") {
            return window.recommendedAlbums;
        }
        var filter = window.activeSourceFilter.toUpperCase();
        var res = [];
        for (var i = 0; i < window.recommendedAlbums.length; ++i) {
            var item = window.recommendedAlbums[i];
            if (item.source.toUpperCase() === filter) {
                res.push(item);
            }
        }
        return res.length > 0 ? res : window.recommendedAlbums;
    }

    property var allRecommendedTracks: [
        // VK
        { id: "vk-1", title: "Minor", artist: "Miyagi & Andy Panda", durationStr: "2:54", source: "VK", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/miyagi-minor.jpg" },
        { id: "vk-2", title: "Самый пьяный округ в районе", artist: "MACAN", durationStr: "2:38", source: "VK", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/macan-district.jpg" },
        { id: "vk-3", title: "Сансара", artist: "Баста", durationStr: "3:48", source: "VK", isLibrary: true, thumbnailUrl: "qrc:/ui/android/assets/covers/basta-sansara.jpg" },
        { id: "vk-4", title: "Боже, храни кьют-рок", artist: "Дора", durationStr: "2:22", source: "VK", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/dora-cute-rock.jpg" },
        { id: "vk-5", title: "WILD EA$T", artist: "SALUKI", durationStr: "3:05", source: "VK", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/saluki-wildeast.jpg" },
        // SoundCloud
        { id: "sc-1", title: "PHUNERAL", artist: "PHARAOH", durationStr: "2:40", source: "SoundCloud", isLibrary: true, thumbnailUrl: "qrc:/ui/android/assets/covers/pharaoh-phuneral.jpg" },
        { id: "sc-2", title: "Close Eyes", artist: "DVRST", durationStr: "2:12", source: "SoundCloud", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/dvrst-close-eyes.jpg" },
        { id: "sc-3", title: "ODIUM", artist: "LXST CXNTURY", durationStr: "2:36", source: "SoundCloud", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/lxst-cxntury-odium.jpg" },
        { id: "sc-4", title: "Why Not", artist: "Ghostface Playa", durationStr: "2:48", source: "SoundCloud", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/ghostface-why-not.jpg" },
        // Yandex
        { id: "ya-1", title: "По барам", artist: "Anna Asti", durationStr: "3:56", source: "Yandex", isLibrary: true, thumbnailUrl: "qrc:/ui/android/assets/covers/anna-asti-bars.jpg" },
        { id: "ya-2", title: "Комета", artist: "JONY", durationStr: "2:38", source: "Yandex", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/jony-kometa.jpg" },
        { id: "ya-3", title: "Credo", artist: "Zivert", durationStr: "3:24", source: "Yandex", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/zivert-credo.jpg" },
        // YouTube
        { id: "yt-1", title: "Believer", artist: "Imagine Dragons", durationStr: "3:24", source: "YouTube", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/imagine-dragons-believer.jpg" },
        { id: "yt-2", title: "Blinding Lights", artist: "The Weeknd", durationStr: "3:20", source: "YouTube", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/weeknd-blinding-lights.jpg" },
        { id: "yt-3", title: "In the End", artist: "Linkin Park", durationStr: "3:36", source: "YouTube", isLibrary: true, thumbnailUrl: "qrc:/ui/android/assets/covers/linkin-park-in-the-end.jpg" },
        { id: "yt-4", title: "Do I Wanna Know?", artist: "Arctic Monkeys", durationStr: "4:32", source: "YouTube", isLibrary: false, thumbnailUrl: "qrc:/ui/android/assets/covers/arctic-monkeys-do-i-wanna-know.jpg" }
    ]

    function getFilteredTracks() {
        if (!window.activeSourceFilter || window.activeSourceFilter === "All") {
            return window.allRecommendedTracks;
        }
        var filter = window.activeSourceFilter.toUpperCase();
        var res = [];
        for (var i = 0; i < window.allRecommendedTracks.length; ++i) {
            var track = window.allRecommendedTracks[i];
            if (track.source.toUpperCase() === filter) {
                res.push(track);
            }
        }
        return res.length > 0 ? res : window.allRecommendedTracks;
    }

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

    function showToast(msg) {
        toastItem.show(msg)
    }

    readonly property bool isCurrentSourceFilterAuthorized: {
        var _vk = player ? player.isVkAuthorized : false;
        var _sc = player ? player.isSoundCloudAuthorized : false;
        var _ya = player ? player.isYandexAuthorized : false;
        var _yt = player ? player.isYouTubeAuthorized : false;
        return player ? player.isSourceAuthorized(window.activeSourceFilter) : true;
    }

    property color colBgBase: (player && player.themeBaseColor) ? Qt.color(player.themeBaseColor) : "#09090C"
    property color colBgSurfaceElevated: (player && player.themeSurfaceColor) ? Qt.color(player.themeSurfaceColor) : "#16161D"
    property color colAccentGreen: (player && player.themeAccentColor) ? Qt.color(player.themeAccentColor) : "#47B881"
    property color colAccentActive: (player && player.isSourceReactiveAccent) ? Qt.color(player.getSourceColor(player.currentTrackSource || player.searchSource)) : colAccentGreen
    readonly property color colBgSurface: Qt.darker(colBgBase, 0.85)
    readonly property color colBgHighlight: Qt.lighter(colBgSurfaceElevated, 1.25)
    readonly property color colBorderShell: "#14FFFFFF"
    readonly property color colBorderInner: "#0DFFFFFF"
    readonly property color colAccentGreenDim: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.15)
    readonly property color colAccentGreenHl: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.08)
    readonly property color colAccentActiveDim: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.15)
    readonly property color colAccentActiveHl: Qt.rgba(colAccentActive.r, colAccentActive.g, colAccentActive.b, 0.08)
    readonly property color colTextPrimary: "#FFFFFF"
    readonly property color colTextSecondary: "#9E9EA8"
    readonly property color colTextSubdued: "#5C5C66"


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

        // Общая фоновая подложка приложения (меняется пользователем в настройках)
        Rectangle {
            anchors.fill: parent
            color: window.colBgBase
            z: -1
        }

        // ---------------------------------------------------------------------
        // ВЕРХНЯЯ ШАПКА (Динамическая для активной вкладки)
        // ---------------------------------------------------------------------
        Rectangle {
            id: headerBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 56
            color: window.colBgBase
            z: 10

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 16
                spacing: 8

                // Заголовок вкладки
                Text {
                    id: headerTitleText
                    text: {
                        switch (window.currentTab) {
                            case 0: return "Избранное"
                            case 1: return "Поиск"
                            case 2: return "Распознавание"
                            case 3: return "Медиатека"
                            case 4: return "Настройки"
                            default: return "VKAudioPlayer"
                        }
                    }
                    font.pixelSize: 22
                    font.bold: true
                    color: window.colTextPrimary
                    Layout.fillWidth: true
                }

                // Правые кнопки в шапке (для вкладки Медиатека: Ссылка + Создать плейлист)
                RowLayout {
                    visible: window.currentTab === 3
                    spacing: 8

                    Rectangle {
                        width: 34
                        height: 34
                        radius: 17
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "link"
                            size: 16
                            color: window.colTextPrimary
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: networkPlaylistModal.open()
                        }
                    }

                    Rectangle {
                        width: 34
                        height: 34
                        radius: 17
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "plus"
                            size: 16
                            color: window.colTextPrimary
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: createPlaylistDialog.open()
                        }
                    }
                }

                // Кнопка выбора источника (ТОЛЬКО ИКОНКА СЕРВИСА + микро-стрелочка)
                // Отображается на вкладках Главная и Поиск
                Rectangle {
                    id: sourceFilterBtn
                    visible: window.currentTab === 0 || window.currentTab === 1
                    width: 44
                    height: 32
                    radius: 16
                    color: window.colBgSurfaceElevated
                    border.color: window.colBorderShell

                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        // Иконка активного источника
                        Item {
                            width: 16
                            height: 16

                            // Если Все источники -> Globe
                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "globe"
                                size: 14
                                color: window.colTextSecondary
                                visible: (window.currentTab === 0 ? window.activeSourceFilter : player.searchSource) === "All"
                            }

                            // Если конкретный сервис -> SourceBadge
                            SourceBadge {
                                anchors.centerIn: parent
                                sourceName: window.currentTab === 0 ? window.activeSourceFilter : player.searchSource
                                badgeSize: 11
                                visible: (window.currentTab === 0 ? window.activeSourceFilter : player.searchSource) !== "All"
                            }
                        }

                        ArgonIcon {
                            name: "chevron-down"
                            size: 10
                            color: window.colTextSubdued
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: sourceDropdownMenu.open()
                    }
                }
            }

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: window.colBorderInner
            }
        }

        // ---------------------------------------------------------------------
        // ОБЛАСТЬ КОНТЕНТА (5 ЭКРАНОВ)
        // ---------------------------------------------------------------------
        Item {
            anchors.top: headerBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: (miniPlayerBar.visible && !miniPlayerBar.isDismissed) ? miniPlayerBar.top : bottomNavBar.top
            anchors.bottomMargin: 8
            clip: true

            // -----------------------------------------------------------------
            // ДОЧЕРНИЙ ЭКРАН (Подробный просмотр сервиса, альбома, плейлиста)
            // -----------------------------------------------------------------
            SubScreen {
                id: subScreen
                z: 50
                albumsList: window.recommendedAlbums

                onBackClicked: {
                    subScreen.goBack()
                }
                onShuffleClicked: {
                    player.shuffleTracks()
                    window.showToast("Список перемешан и запущен")
                }
                onSortClicked: {
                    sortSheet.open()
                }
                onTrackClicked: function(index) {
                    player.playTrackAtIndex(index)
                }
                onLikeClicked: function(index, isLibrary) {
                    if (isLibrary) {
                        player.removeTrackFromFavorites(index)
                    } else {
                        player.addTrackToFavorites(index)
                    }
                }
                onMoreClicked: function(index, title, artist, isLibrary) {
                    trackActionSheet.trackIndex = index
                    trackActionSheet.trackTitle = title
                    trackActionSheet.trackArtist = artist
                    trackActionSheet.isLibrary = isLibrary
                    trackActionSheet.open()
                }
                onAlbumSelected: function(albumTitle, albumArtist, albumSource) {
                    subScreen.previousViewMode = "albums"
                    subScreen.customTracksList = []
                    player.openAlbum(albumTitle, albumArtist, albumSource || window.activeSourceFilter)
                    subScreen.title = albumTitle
                    subScreen.subtitle = albumArtist + " • Альбом (" + (albumSource || window.activeSourceFilter) + ")"
                    subScreen.viewMode = "tracks"
                    subScreen.isOpen = true
                }
            }

            // =================================================================
            // ВКЛАДКА 0: ГЛАВНАЯ (Избранное по сервисам + Рекомендации)
            // =================================================================
            Flickable {
                id: homeFlickable
                visible: window.currentTab === 0
                anchors.fill: parent
                contentWidth: width
                contentHeight: homeColumn.implicitHeight + 30
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                ColumnLayout {
                    id: homeColumn
                    width: parent.width - 32
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 16

                    Item { height: 4 } // Отступ сверху

                    // 1. БОЛЬШОЙ БЛОК ВЫБРАННОГО ИСТОЧНИКА / ПЛАШКА АВТОРИЗАЦИИ (ВЫСОТА ~2X: 180, РАДИУС: 10)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: window.isCurrentSourceFilterAuthorized ? 180 : 120
                        implicitHeight: Layout.preferredHeight
                        height: Layout.preferredHeight
                        radius: 10
                        color: window.colBgSurfaceElevated
                        border.color: !window.isCurrentSourceFilterAuthorized ? Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.4) : window.colBorderShell
                        border.width: !window.isCurrentSourceFilterAuthorized ? 1.5 : 1

                        // --- ВАРИАНТ А: ТРЕБУЕТСЯ АВТОРИЗАЦИЯ ---
                        Item {
                            anchors.fill: parent
                            anchors.margins: 16
                            visible: !window.isCurrentSourceFilterAuthorized

                            RowLayout {
                                anchors.fill: parent
                                spacing: 14

                                SourceBadge {
                                    sourceName: window.activeSourceFilter
                                    badgeSize: 32
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    Text {
                                        text: "Требуется авторизация"
                                        font.pixelSize: 16
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Войдите в " + window.getSourceName(window.activeSourceFilter) + " для доступа к медиатеке"
                                        font.pixelSize: 12
                                        color: window.colTextSecondary
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Rectangle {
                                    width: 90
                                    height: 40
                                    radius: 20
                                    color: window.colAccentActive

                                    Text {
                                        anchors.centerIn: parent
                                        text: "ВОЙТИ"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: "#09090C"
                                    }

                                    MouseArea {
                                        anchors.fill: parent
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
                        }

                        // --- ВАРИАНТ Б: АВТОРИЗОВАН (БОЛЬШОЙ ГЛАВНЫЙ БЛОК - 180px, РАДИУС 10) ---
                        Item {
                            anchors.fill: parent
                            anchors.margins: 18
                            visible: window.isCurrentSourceFilterAuthorized

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        height: 28
                                        radius: 14
                                        color: window.colAccentActiveDim
                                        border.color: Qt.rgba(window.colAccentActive.r, window.colAccentActive.g, window.colAccentActive.b, 0.3)
                                        Layout.preferredWidth: heroBadgeRow.implicitWidth + 20

                                        RowLayout {
                                            id: heroBadgeRow
                                            anchors.centerIn: parent
                                            spacing: 6

                                            SourceBadge {
                                                sourceName: window.activeSourceFilter
                                                badgeSize: 14
                                            }

                                            Text {
                                                text: "ИЗБРАННАЯ КОЛЛЕКЦИЯ"
                                                font.pixelSize: 10
                                                font.bold: true
                                                color: window.colAccentActive
                                            }
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    // Большая круглая кнопка воспроизведения
                                    Rectangle {
                                        width: 48
                                        height: 48
                                        radius: 24
                                        color: window.colAccentActive

                                        ArgonIcon {
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: 1.5
                                            name: "play"
                                            size: 20
                                            color: "#09090C"
                                        }
                                    }
                                }

                                Text {
                                    text: window.getSourceName(window.activeSourceFilter)
                                    font.pixelSize: 22
                                    font.bold: true
                                    color: window.colTextPrimary
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }

                                Text {
                                    text: window.activeSourceFilter === "Offline" ? "Скачанные треки, сохраненные локально на этом устройстве" :
                                          (window.activeSourceFilter === "All" ? "Все сохраненные аудиозаписи из всех подключенных источников" : "Медиатека и любимые сохраненные треки")
                                    font.pixelSize: 13
                                    color: window.colTextSecondary
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }

                                Item { Layout.fillHeight: true }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Text {
                                        text: "Открыть коллекцию"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colAccentActive
                                    }

                                    Text {
                                        text: "→"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colAccentActive
                                    }
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    player.openFavoritesForSource(window.activeSourceFilter)
                                    subScreen.title = window.getSourceName(window.activeSourceFilter)
                                    subScreen.subtitle = (window.activeSourceFilter === "Offline" ? "Скачанные треки" : (window.activeSourceFilter === "All" ? "Все источники" : "Избранное " + window.getSourceName(window.activeSourceFilter)))
                                    subScreen.viewMode = "tracks"
                                    subScreen.isOpen = true
                                }
                            }
                        }
                    }

                    // 2. ЗАГОЛОВОК "РЕКОМЕНДАЦИИ" В СТИЛЕ "ИЗБРАННОЕ"
                    Text {
                        text: "Рекомендации"
                        font.pixelSize: 22
                        font.bold: true
                        color: window.colTextPrimary
                        Layout.topMargin: 8
                    }

                    // 3. СЕКЦИЯ АЛЬБОМОВ
                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            text: "Альбомы"
                            font.pixelSize: 16
                            font.bold: true
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        Text {
                            text: "Перейти →"
                            font.pixelSize: 12
                            font.bold: true
                            color: window.colAccentActive

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    subScreen.title = "Все альбомы"
                                    subScreen.subtitle = "Релизы (" + (window.activeSourceFilter === "All" ? "Все источники" : window.activeSourceFilter) + ")"
                                    subScreen.albumsList = window.getFilteredAlbums()
                                    subScreen.customTracksList = []
                                    subScreen.previousViewMode = ""
                                    subScreen.viewMode = "albums"
                                    subScreen.isOpen = true
                                }
                            }
                        }
                    }

                    // Виниловая карусель альбомов
                    Flickable {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 145
                        contentWidth: albumsRow.implicitWidth + 8
                        contentHeight: height
                        boundsBehavior: Flickable.StopAtBounds
                        clip: false

                        RowLayout {
                            id: albumsRow
                            spacing: 14
                            height: parent.height

                            Repeater {
                                model: window.getFilteredAlbums()

                                delegate: ColumnLayout {
                                    width: 120
                                    spacing: 4

                                    Item {
                                        width: 120
                                        height: 104

                                        // Vinyl Disc slipping behind the jacket
                                        Rectangle {
                                            x: 18
                                            y: 4
                                            width: 96
                                            height: 96
                                            radius: 48
                                            color: "#121216"
                                            border.color: "#1FFFFFFF"

                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 72
                                                height: 72
                                                radius: 36
                                                color: "transparent"
                                                border.color: "#0DFFFFFF"
                                            }
                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 48
                                                height: 48
                                                radius: 24
                                                color: "transparent"
                                                border.color: "#12FFFFFF"
                                            }
                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 24
                                                height: 24
                                                radius: 12
                                                color: modelData.source === "VK" ? "#0077FF" : (modelData.source === "SoundCloud" ? "#FF5500" : (modelData.source === "Yandex" ? "#FC3F1D" : "#FF0000"))
                                                border.color: "#000000"
                                                border.width: 2
                                            }
                                        }

                                        // Vinyl Jacket
                                        Rectangle {
                                            x: 0
                                            y: 0
                                            width: 100
                                            height: 100
                                            radius: 10
                                            color: modelData.color
                                            border.color: window.colBorderShell
                                            clip: true

                                            Image {
                                                anchors.fill: parent
                                                source: modelData.coverUrl || ""
                                                sourceSize: Qt.size(200, 200)
                                                fillMode: Image.PreserveAspectCrop
                                                asynchronous: true
                                                visible: status === Image.Ready
                                            }

                                            Item {
                                                anchors.centerIn: parent
                                                width: 44
                                                height: 44
                                                visible: !modelData.coverUrl

                                                ArgonIcon {
                                                    anchors.centerIn: parent
                                                    name: "disc"
                                                    size: 40
                                                    color: "#3A3A48"
                                                }
                                            }

                                            SourceBadge {
                                                anchors.bottom: parent.bottom
                                                anchors.right: parent.right
                                                anchors.margins: 4
                                                sourceName: modelData.source
                                                badgeSize: 11
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                onClicked: {
                                                    subScreen.previousViewMode = ""
                                                    subScreen.customTracksList = []
                                                    player.openAlbum(modelData.title, modelData.artist, modelData.source)
                                                    subScreen.title = modelData.title
                                                    subScreen.subtitle = modelData.artist + " • Альбом (" + modelData.source + ")"
                                                    subScreen.viewMode = "tracks"
                                                    subScreen.isOpen = true
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        text: modelData.title
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colTextPrimary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: modelData.artist
                                        font.pixelSize: 10
                                        color: window.colTextSecondary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }
                    }

                    // 4. СЕКЦИЯ ТРЕКОВ
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4

                        Text {
                            text: "Треки"
                            font.pixelSize: 16
                            font.bold: true
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        Text {
                            text: "Перейти →"
                            font.pixelSize: 12
                            font.bold: true
                            color: window.colAccentActive

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    subScreen.title = "Все треки"
                                    subScreen.subtitle = "Рекомендации (" + (window.activeSourceFilter === "All" ? "Все источники" : window.activeSourceFilter) + ")"
                                    subScreen.customTracksList = window.getFilteredTracks()
                                    subScreen.previousViewMode = ""
                                    subScreen.viewMode = "tracks"
                                    subScreen.isOpen = true
                                }
                            }
                        }
                    }

                    // Список треков
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Repeater {
                            model: window.getFilteredTracks()

                            delegate: TrackDelegate {
                                Layout.fillWidth: true

                                onTrackClicked: {
                                    player.playRecommendedTrack(modelData.title, modelData.artist, modelData.source, modelData.thumbnailUrl)
                                }
                                onLikeClicked: {
                                    modelData.isLibrary = !modelData.isLibrary
                                    window.showToast(modelData.isLibrary ? "Добавлено в избранное " + modelData.source : "Удалено из избранного " + modelData.source)
                                }
                                onMoreClicked: {
                                    trackActionSheet.trackIndex = -1
                                    trackActionSheet.trackTitle = modelData.title || "Трек"
                                    trackActionSheet.trackArtist = modelData.artist || ""
                                    trackActionSheet.isLibrary = modelData.isLibrary
                                    trackActionSheet.open()
                                }
                            }
                        }
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 1: ПОИСК (Search)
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
                    height: 44
                    radius: 10
                    color: window.colBgSurfaceElevated
                    border.color: searchTextInput.activeFocus ? window.colAccentActive : window.colBorderShell

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 8

                        ArgonIcon {
                            name: "search"
                            size: 16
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
                                text: "Треки, артисты, альбомы..."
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
                                onTriggered: {
                                    player.search(searchTextInput.text.trim())
                                }
                            }
                        }

                        Rectangle {
                            width: 24
                            height: 24
                            radius: 12
                            color: "transparent"
                            visible: searchTextInput.text !== ""

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 12
                                color: window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: searchTextInput.text = ""
                            }
                        }
                    }
                }

                // --- СОСТОЯНИЕ 1: ИСТОРИЯ ПОИСКА ("Недавнее", когда поле поиска пустое) ---
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: searchTextInput.text.trim() === ""
                    spacing: 12

                    // Заголовок "Недавнее" с кнопкой очистки всей истории (крестик) справа
                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            text: "Недавнее"
                            font.pixelSize: 16
                            font.bold: true
                            color: window.colTextPrimary
                            Layout.fillWidth: true
                        }

                        // Крестик для очистки всей истории
                        Rectangle {
                            width: 32
                            height: 32
                            radius: 16
                            color: "transparent"
                            visible: player && player.searchHistory && player.searchHistory.length > 0

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 14
                                color: window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: player.clearSearchHistory()
                            }
                        }
                    }

                    // Список недавних запросов
                    ListView {
                        id: searchHistoryList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds
                        visible: player && player.searchHistory && player.searchHistory.length > 0
                        model: player ? player.searchHistory : []

                        delegate: Rectangle {
                            width: searchHistoryList.width
                            height: 44
                            radius: 8
                            color: histItemMouse.pressed ? window.colBgHighlight : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 4
                                anchors.rightMargin: 4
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

                                // Крестик для удаления конкретного запроса из истории
                                Rectangle {
                                    width: 32
                                    height: 32
                                    radius: 16
                                    color: "transparent"

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "close"
                                        size: 12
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
                                anchors.rightMargin: 36
                                onClicked: {
                                    searchTextInput.text = modelData
                                    player.search(modelData)
                                }
                            }
                        }
                    }

                    // Заглушка, когда история поиска пуста
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !player || !player.searchHistory || player.searchHistory.length === 0
                        spacing: 12

                        Item { Layout.fillHeight: true }

                        ArgonIcon {
                            Layout.alignment: Qt.AlignHCenter
                            name: "search"
                            size: 44
                            color: window.colTextSubdued
                            opacity: 0.35
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "История поиска пуста"
                            font.pixelSize: 15
                            font.bold: true
                            color: window.colTextSecondary
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Введите запрос для поиска треков, альбомов или артистов"
                            font.pixelSize: 12
                            color: window.colTextSubdued
                        }

                        Item { Layout.fillHeight: true }
                    }
                }

                // --- СОСТОЯНИЕ 2: РЕЗУЛЬТАТЫ ПОИСКА (когда введен поисковый запрос) ---
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: searchTextInput.text.trim() !== ""
                    spacing: 8

                    // Заголовок результатов поиска
                    RowLayout {
                        Layout.fillWidth: true

                        Text {
                            text: "Результаты для: " + searchTextInput.text
                            font.pixelSize: 14
                            font.bold: true
                            color: window.colTextSecondary
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: "Сервис: " + player.searchSource
                            font.pixelSize: 11
                            color: window.colAccentGreen
                        }
                    }

                    // Список результатов
                    ListView {
                        id: searchListView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        model: trackModel
                        clip: true
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds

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

                            onTrackClicked: {
                                player.playTrackAtIndex(model.index)
                            }
                            onLikeClicked: {
                                if (model.isLibrary) {
                                    player.removeTrackFromFavorites(model.index)
                                } else {
                                    player.addTrackToFavorites(model.index)
                                }
                            }
                            onMoreClicked: {
                                trackActionSheet.trackIndex = model.index
                                trackActionSheet.trackTitle = model.title || "Трек"
                                trackActionSheet.trackArtist = model.artist || ""
                                trackActionSheet.isLibrary = model.isLibrary
                                trackActionSheet.open()
                            }
                        }

                        footer: Item {
                            width: searchListView.width
                            height: (player && player.isLoadingMore) ? 54 : 10
                            visible: player ? player.isLoadingMore : false
                            BusyIndicator {
                                anchors.centerIn: parent
                                running: player ? player.isLoadingMore : false
                                width: 28
                                height: 28
                            }
                        }
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 2: РАСПОЗНАВАНИЕ (Shazam / Radar)
            // =================================================================
            ColumnLayout {
                id: shazamTabContainer
                visible: window.currentTab === 2
                anchors.fill: parent
                anchors.margins: 20
                spacing: 24

                Item { Layout.fillHeight: true }

                // Анимированный радар с пульсирующими кольцами
                Item {
                    Layout.alignment: Qt.AlignHCenter
                    width: 220
                    height: 220

                    // Пульсирующие внешние кольца при распознавании
                    Rectangle {
                        id: pulseRing1
                        anchors.centerIn: parent
                        width: 180
                        height: 180
                        radius: 90
                        color: "transparent"
                        border.color: window.colAccentGreen
                        border.width: 1.5
                        opacity: player.isShazamRecognizing ? 0.6 : 0.15

                        NumberAnimation on scale {
                            running: player.isShazamRecognizing
                            loops: Animation.Infinite
                            from: 0.8
                            to: 1.3
                            duration: 1500
                        }
                    }

                    Rectangle {
                        id: pulseRing2
                        anchors.centerIn: parent
                        width: 220
                        height: 220
                        radius: 110
                        color: "transparent"
                        border.color: window.colAccentGreen
                        border.width: 1
                        opacity: player.isShazamRecognizing ? 0.3 : 0.08

                        NumberAnimation on scale {
                            running: player.isShazamRecognizing
                            loops: Animation.Infinite
                            from: 0.9
                            to: 1.45
                            duration: 1500
                        }
                    }

                    // Центральная кнопка радара
                    Rectangle {
                        id: radarCenterBtn
                        anchors.centerIn: parent
                        width: 100
                        height: 100
                        radius: 50
                        color: player.isShazamRecognizing ? window.colAccentActive : window.colBgSurfaceElevated
                        border.color: window.colAccentActive
                        border.width: 2

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "radar"
                            size: 44
                            color: player.isShazamRecognizing ? "#09090C" : window.colAccentActive
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (player.isShazamRecognizing) {
                                    player.resetShazam()
                                } else {
                                    player.startShazamRecognition()
                                }
                            }
                        }
                    }
                }

                // Статус распознавания
                ColumnLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 6

                    Text {
                        text: player.isShazamRecognizing ? "Слушаю аудиопоток..." : (player.shazamResultTitle !== "" ? "Трек распознан!" : "Нажми для поиска трека")
                        font.pixelSize: 18
                        font.bold: true
                        color: window.colTextPrimary
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Text {
                        text: player.shazamStatus !== "" ? player.shazamStatus : "Захват системного аудио или микрофона"
                        font.pixelSize: 12
                        color: window.colTextSecondary
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: 260
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                // Карточка результата распознавания
                Rectangle {
                    Layout.fillWidth: true
                    height: 80
                    radius: 12
                    color: window.colBgSurfaceElevated
                    border.color: window.colAccentGreen
                    visible: player.shazamResultTitle !== ""

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        Rectangle {
                            width: 54
                            height: 54
                            radius: 8
                            color: window.colBgHighlight

                            ArgonIcon {
                                anchors.centerIn: parent
                                name: "disc"
                                size: 28
                                color: window.colAccentGreen
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: player.shazamResultTitle
                                font.pixelSize: 14
                                font.bold: true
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
                            height: 38
                            Layout.preferredWidth: btnShazamSearchRow.implicitWidth + 24
                            radius: 19
                            color: window.colAccentGreen

                            RowLayout {
                                id: btnShazamSearchRow
                                anchors.centerIn: parent
                                spacing: 6

                                ArgonIcon {
                                    name: "search"
                                    size: 14
                                    color: "#09090C"
                                }

                                Text {
                                    text: "Найти трек"
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: "#09090C"
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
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
            // ВКЛАДКА 3: МЕДИАТЕКА (Library - Пользовательские и Сохраненные)
            // =================================================================
            ColumnLayout {
                id: libraryTabContainer
                visible: window.currentTab === 3
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 14

                // Фильтр чипов: Все плейлисты, Пользовательские, Сохраненные
                // (Раздел «Скачанные» убран в Избранное на Главной)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: [
                            { id: "all", name: "Все плейлисты" },
                            { id: "custom", name: "Пользовательские" },
                            { id: "saved", name: "Сохраненные" }
                        ]

                        delegate: Rectangle {
                            height: 30
                            width: chipText.implicitWidth + 24
                            radius: 15
                            color: window.libraryFilter === modelData.id ? window.colAccentActive : window.colBgSurfaceElevated
                            border.color: window.libraryFilter === modelData.id ? window.colAccentActive : window.colBorderShell

                            Text {
                                id: chipText
                                anchors.centerIn: parent
                                text: modelData.name
                                font.pixelSize: 12
                                font.bold: window.libraryFilter === modelData.id
                                color: window.libraryFilter === modelData.id ? "#09090C" : window.colTextSecondary
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: window.libraryFilter = modelData.id
                            }
                        }
                    }
                }

                // Список плейлистов
                ListView {
                    id: playlistListView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    boundsBehavior: Flickable.StopAtBounds

                    model: player.customPlaylists

                    delegate: Rectangle {
                        width: playlistListView.width
                        height: 64
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            Rectangle {
                                width: 40
                                height: 40
                                radius: 8
                                color: window.colBgHighlight

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "queue"
                                    size: 18
                                    color: window.colAccentGreen
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: modelData
                                    font.pixelSize: 14
                                    font.bold: true
                                    color: window.colTextPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: "Пользовательский плейлист"
                                    font.pixelSize: 11
                                    color: window.colTextSecondary
                                }
                            }

                            // Кнопка удаления
                            Rectangle {
                                width: 32
                                height: 32
                                radius: 16
                                color: "transparent"

                                ArgonIcon {
                                    anchors.centerIn: parent
                                    name: "trash"
                                    size: 14
                                    color: window.colTextSubdued
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: player.deletePlaylist(modelData)
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            anchors.rightMargin: 48
                            onClicked: {
                                player.playCustomPlaylist(modelData)
                                subScreen.title = modelData
                                subScreen.subtitle = "Пользовательский плейлист"
                                subScreen.viewMode = "tracks"
                                subScreen.isOpen = true
                            }
                        }
                    }
                }

                // Если плейлистов нет
                Rectangle {
                    Layout.fillWidth: true
                    height: 120
                    radius: 12
                    color: window.colBgSurfaceElevated
                    border.color: window.colBorderShell
                    visible: player.customPlaylists.length === 0

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 8

                        Text {
                            text: "Нет созданных плейлистов"
                            font.pixelSize: 13
                            color: window.colTextSecondary
                            Layout.alignment: Qt.AlignHCenter
                        }

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            width: 140
                            height: 32
                            radius: 8
                            color: window.colAccentGreen

                            Text {
                                anchors.centerIn: parent
                                text: "Создать плейлист"
                                font.pixelSize: 12
                                font.bold: true
                                color: "#09090C"
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: createPlaylistDialog.open()
                            }
                        }
                    }
                }
            }

            // =================================================================
            // ВКЛАДКА 4: НАСТРОЙКИ (Settings)
            // =================================================================
            Flickable {
                id: settingsFlickable
                visible: window.currentTab === 4
                anchors.fill: parent
                contentWidth: width
                contentHeight: settingsCol.implicitHeight + 40
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                onVisibleChanged: {
                    if (visible && player) {
                        player.refreshStorageInfo()
                    }
                }

                ColumnLayout {
                    id: settingsCol
                    width: parent.width - 32
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 16

                    Item { height: 2 }

                    // Секция 1: Подключенные сервисы
                    Text {
                        text: "Подключенные сервисы"
                        font.pixelSize: 14
                        font.bold: true
                        color: window.colTextSecondary
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: servicesListCol.implicitHeight + 16
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: servicesListCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            // 1. VKontakte
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    SourceBadge { sourceName: "VK"; badgeSize: 14 }

                                    Text {
                                        text: "VKontakte"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        text: player.isVkAuthorized ? "Авторизован • Синхронизировано" : "Не авторизован"
                                        font.pixelSize: 11
                                        font.bold: true
                                        color: player.isVkAuthorized ? window.colAccentGreen : window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 38
                                    radius: 8
                                    color: player.isVkAuthorized ? Qt.rgba(0.9, 0.36, 0.36, 0.15) : Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.15)
                                    border.color: player.isVkAuthorized ? "#E05D5D" : window.colAccentGreen
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: player.isVkAuthorized ? "ВЫЙТИ ИЗ АККАУНТА" : "ВОЙТИ В АККАУНТ"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: player.isVkAuthorized ? "#E05D5D" : window.colAccentGreen
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (player.isVkAuthorized) {
                                                player.logout("VK")
                                            } else {
                                                authDialog.openForService("VK")
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 2. SoundCloud
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    SourceBadge { sourceName: "SoundCloud"; badgeSize: 14 }

                                    Text {
                                        text: "SoundCloud"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        text: player.isSoundCloudAuthorized ? "Авторизован • Синхронизировано" : "Публичный API / OAuth"
                                        font.pixelSize: 11
                                        font.bold: true
                                        color: player.isSoundCloudAuthorized ? window.colAccentGreen : window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 38
                                    radius: 8
                                    color: player.isSoundCloudAuthorized ? Qt.rgba(0.9, 0.36, 0.36, 0.15) : Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.15)
                                    border.color: player.isSoundCloudAuthorized ? "#E05D5D" : window.colAccentGreen
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: player.isSoundCloudAuthorized ? "ВЫЙТИ ИЗ АККАУНТА" : "ВХОД ЧЕРЕЗ WEB"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: player.isSoundCloudAuthorized ? "#E05D5D" : window.colAccentGreen
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (player.isSoundCloudAuthorized) {
                                                player.logout("SoundCloud")
                                            } else {
                                                player.startWebViewAuth("SoundCloud")
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 3. Yandex Music
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    SourceBadge { sourceName: "Yandex"; badgeSize: 14 }

                                    Text {
                                        text: "Яндекс Музыка"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        text: player.isYandexAuthorized ? "Авторизован • Синхронизировано" : "Токен авторизации"
                                        font.pixelSize: 11
                                        font.bold: true
                                        color: player.isYandexAuthorized ? window.colAccentGreen : window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 38
                                    radius: 8
                                    color: player.isYandexAuthorized ? Qt.rgba(0.9, 0.36, 0.36, 0.15) : Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.15)
                                    border.color: player.isYandexAuthorized ? "#E05D5D" : window.colAccentGreen
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: player.isYandexAuthorized ? "ВЫЙТИ ИЗ АККАУНТА" : "ВХОД ЧЕРЕЗ WEB / ТОКЕН"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: player.isYandexAuthorized ? "#E05D5D" : window.colAccentGreen
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (player.isYandexAuthorized) {
                                                player.logout("Yandex")
                                            } else {
                                                player.startWebViewAuth("Yandex")
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 4. YouTube Music
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    SourceBadge { sourceName: "YouTube"; badgeSize: 14 }

                                    Text {
                                        text: "YouTube Music"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        text: player.isYouTubeAuthorized ? "Авторизован • Синхронизировано" : "Сессия и po_token"
                                        font.pixelSize: 11
                                        font.bold: true
                                        color: player.isYouTubeAuthorized ? window.colAccentGreen : window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 38
                                    radius: 8
                                    color: player.isYouTubeAuthorized ? Qt.rgba(0.9, 0.36, 0.36, 0.15) : Qt.rgba(window.colAccentGreen.r, window.colAccentGreen.g, window.colAccentGreen.b, 0.15)
                                    border.color: player.isYouTubeAuthorized ? "#E05D5D" : window.colAccentGreen
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: player.isYouTubeAuthorized ? "ВЫЙТИ ИЗ АККАУНТА" : "ВХОД ЧЕРЕЗ WEB"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: player.isYouTubeAuthorized ? "#E05D5D" : window.colAccentGreen
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            if (player.isYouTubeAuthorized) {
                                                player.logout("YouTube")
                                            } else {
                                                player.startWebViewAuth("YouTube")
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Секция 2: Оформление и Тема
                    Text {
                        text: "Оформление интерфейса"
                        font.pixelSize: 14
                        font.bold: true
                        color: window.colTextSecondary
                        Layout.topMargin: 4
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: themeSettingsCol.implicitHeight + 20
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: themeSettingsCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            // 1. Основной фон приложения
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Основной фон приложения"
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Фоновый цвет всех экранов, верхней и нижней панели"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 40
                                    radius: 8
                                    color: window.colBgHighlight
                                    border.color: window.colBorderInner

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 10

                                        Rectangle {
                                            width: 22
                                            height: 22
                                            radius: 6
                                            color: window.colBgBase
                                            border.color: "#33FFFFFF"
                                            border.width: 1
                                        }

                                        Text {
                                            text: player.themeBaseColor
                                            font.pixelSize: 13
                                            font.family: "JetBrains Mono"
                                            font.bold: true
                                            color: window.colTextPrimary
                                        }

                                        Item { Layout.fillWidth: true }

                                        Text {
                                            text: "Выбрать цвет →"
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: window.colAccentGreen
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            colorPickerSheet.currentTargetKey = "base"
                                            colorPickerSheet.open("Основной фон", player.themeBaseColor, "#09090C")
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 2. Поверхность блоков
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Поверхность блоков"
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Цвет карточек, панелей и элементов интерфейса"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 40
                                    radius: 8
                                    color: window.colBgHighlight
                                    border.color: window.colBorderInner

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 10

                                        Rectangle {
                                            width: 22
                                            height: 22
                                            radius: 6
                                            color: window.colBgSurfaceElevated
                                            border.color: "#33FFFFFF"
                                            border.width: 1
                                        }

                                        Text {
                                            text: player.themeSurfaceColor
                                            font.pixelSize: 13
                                            font.family: "JetBrains Mono"
                                            font.bold: true
                                            color: window.colTextPrimary
                                        }

                                        Item { Layout.fillWidth: true }

                                        Text {
                                            text: "Выбрать цвет →"
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: window.colAccentGreen
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            colorPickerSheet.currentTargetKey = "surface"
                                            colorPickerSheet.open("Поверхность блоков", player.themeSurfaceColor, "#16161D")
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 3. Цвет акцента и выделения
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Цвет акцента и выделения"
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Цвет кнопок, ползунков и активных состояний"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 40
                                    radius: 8
                                    color: window.colBgHighlight
                                    border.color: window.colBorderInner

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 10

                                        Rectangle {
                                            width: 22
                                            height: 22
                                            radius: 6
                                            color: window.colAccentGreen
                                            border.color: "#33FFFFFF"
                                            border.width: 1
                                        }

                                        Text {
                                            text: player.themeAccentColor
                                            font.pixelSize: 13
                                            font.family: "JetBrains Mono"
                                            font.bold: true
                                            color: window.colTextPrimary
                                        }

                                        Item { Layout.fillWidth: true }

                                        Text {
                                            text: "Выбрать цвет →"
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: window.colAccentGreen
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            colorPickerSheet.currentTargetKey = "accent"
                                            colorPickerSheet.open("Цвет акцента", player.themeAccentColor, "#47B881")
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // 4. Динамический акцент источника
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Динамический акцент источника"
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Синхронизировать цвет акцентов с текущим сервисом (VK, YouTube, SoundCloud, Yandex)"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Switch {
                                    checked: player ? player.isSourceReactiveAccent : false
                                    onToggled: {
                                        if (player) {
                                            player.setSourceReactiveAccent(checked)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Обложка по умолчанию
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: defaultCoverCol.implicitHeight + 24
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: defaultCoverCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Text {
                                    text: "Обложка по умолчанию"
                                    font.pixelSize: 13
                                    font.bold: true
                                    color: window.colTextPrimary
                                }

                                Text {
                                    text: "Используется для треков без обложки"
                                    font.pixelSize: 11
                                    color: window.colTextSecondary
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12

                                // 44x44 preview thumbnail with rounded corners
                                Rectangle {
                                    width: 44
                                    height: 44
                                    radius: 8
                                    color: window.colBgHighlight
                                    border.color: window.colBorderInner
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
                                        size: 22
                                        color: window.colTextSecondary
                                        visible: !(player && player.customDefaultCoverUrl !== "")
                                    }
                                }

                                // Button "Выбрать изображение"
                                Rectangle {
                                    height: 38
                                    implicitWidth: btnPickRow.implicitWidth + 24
                                    radius: 8
                                    color: btnPickMa.pressed ? Qt.darker(window.colAccentGreen, 1.15) : window.colAccentGreen

                                    RowLayout {
                                        id: btnPickRow
                                        anchors.centerIn: parent
                                        spacing: 6

                                        ArgonIcon {
                                            name: "image"
                                            size: 15
                                            color: "#000000"
                                        }

                                        Text {
                                            text: "Выбрать изображение"
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: "#000000"
                                        }
                                    }

                                    MouseArea {
                                        id: btnPickMa
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (player) {
                                                player.triggerHaptic()
                                                player.pickCustomDefaultCover()
                                            }
                                        }
                                    }
                                }

                                // Button "Сбросить"
                                Rectangle {
                                    height: 38
                                    implicitWidth: btnResetRow.implicitWidth + 20
                                    radius: 8
                                    color: btnResetMa.pressed ? window.colBgHighlight : "transparent"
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
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: window.colTextSecondary
                                        }
                                    }

                                    MouseArea {
                                        id: btnResetMa
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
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

                    // Секция 3: Воспроизведение и Аудио
                    Text {
                        text: "Воспроизведение и Аудио"
                        font.pixelSize: 14
                        font.bold: true
                        color: window.colTextSecondary
                        Layout.topMargin: 4
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: audioSettingsCol.implicitHeight + 16
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: audioSettingsCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            Item {
                                Layout.fillWidth: true
                                implicitHeight: eqRowLayout.implicitHeight

                                RowLayout {
                                    id: eqRowLayout
                                    anchors.fill: parent

                                    ArgonIcon { name: "sliders"; size: 16; color: window.colAccentGreen }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text { text: "10-полосный эквалайзер"; font.pixelSize: 13; font.bold: true; color: window.colTextPrimary }
                                        Text { text: "DSP Biquad фильтры 32-bit Float"; font.pixelSize: 11; color: window.colTextSecondary }
                                    }

                                    Text {
                                        text: "Настроить →"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colAccentGreen
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: equalizerSheet.open()
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // Кроссфейд
                            RowLayout {
                                Layout.fillWidth: true

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Кроссфейд (плавный переход)"; font.pixelSize: 13; font.bold: true; color: window.colTextPrimary }
                                    Text { text: player.isCrossfade ? (player.crossfadeDuration + " сек") : "Выключен"; font.pixelSize: 11; color: window.colTextSecondary }
                                }

                                Switch {
                                    checked: player.isCrossfade
                                    onToggled: player.setCrossfade(checked)
                                }
                            }

                            // Слайдер кроссфейда
                            RowLayout {
                                Layout.fillWidth: true
                                visible: player.isCrossfade
                                spacing: 8

                                Text { text: "1с"; font.pixelSize: 10; color: window.colTextSubdued }

                                Slider {
                                    Layout.fillWidth: true
                                    from: 1
                                    to: 12
                                    stepSize: 1
                                    value: player.crossfadeDuration
                                    onMoved: player.setCrossfadeDuration(Math.round(value))
                                }

                                Text { text: "12с"; font.pixelSize: 10; color: window.colTextSubdued }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // Выравнивание громкости (Нормализация)
                            RowLayout {
                                Layout.fillWidth: true

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Выравнивание громкости (Нормализация)"; font.pixelSize: 13; font.bold: true; color: window.colTextPrimary }
                                    Text {
                                        text: "Автоматически сглаживает разницу громкости между тихими и громкими треками"
                                        font.pixelSize: 11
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

                            // Тактильный виброотклик (Haptic Feedback)
                            RowLayout {
                                Layout.fillWidth: true

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: "Тактильный виброотклик (Haptic Feedback)"; font.pixelSize: 13; font.bold: true; color: window.colTextPrimary }
                                    Text { text: "Легкая вибрация при нажатии на кнопки управления и лайки"; font.pixelSize: 11; color: window.colTextSecondary }
                                }

                                Switch {
                                    checked: player.isHapticEnabled
                                    onToggled: {
                                        player.setHapticEnabled(checked)
                                        if (checked) {
                                            player.triggerHaptic()
                                        }
                                    }
                                }
                            }

                        }
                    }

                    // Секция 4: Память и кэш
                    Text {
                        text: "Память и кэш"
                        font.pixelSize: 14
                        font.bold: true
                        color: window.colTextSecondary
                        Layout.topMargin: 4
                    }

                    // Карточка 1: Обзор хранилища устройства
                    Rectangle {
                        id: storageOverviewCard
                        Layout.fillWidth: true
                        implicitHeight: storageOverviewCol.implicitHeight + 24
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: storageOverviewCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            // Заголовок: иконка + память устройства + кнопка обновления
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    width: 34
                                    height: 34
                                    radius: 8
                                    color: window.colAccentGreenDim

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "hard-drive"
                                        size: 16
                                        color: window.colAccentGreen
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Память устройства"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Свободно: " + player.availableDiskSpaceFormatted + " из " + player.totalDiskSpaceFormatted
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }

                                Rectangle {
                                    width: 32
                                    height: 32
                                    radius: 16
                                    color: storageRefreshMa.pressed ? window.colAccentGreenDim : window.colBgHighlight
                                    border.color: window.colBorderShell

                                    ArgonIcon {
                                        id: storageRefreshIcon
                                        anchors.centerIn: parent
                                        name: "refresh"
                                        size: 14
                                        color: storageRefreshMa.pressed ? window.colAccentGreen : window.colTextSecondary

                                        RotationAnimation on rotation {
                                            id: storageSpinAnim
                                            running: false
                                            from: 0
                                            to: 360
                                            duration: 500
                                            loops: 1
                                        }
                                    }

                                    MouseArea {
                                        id: storageRefreshMa
                                        anchors.fill: parent
                                        onClicked: {
                                            storageSpinAnim.restart()
                                            player.refreshStorageInfo()
                                            window.showToast("Данные хранилища обновлены")
                                        }
                                    }
                                }
                            }

                            // Горизонтальный прогресс-бар использования памяти
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Занято хранилища"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: player.storageUsagePercent.toFixed(1) + "%"
                                        font.pixelSize: 11
                                        font.bold: true
                                        color: player.storageUsagePercent > 90 ? "#E05D5D" : (player.storageUsagePercent > 75 ? "#F2994A" : window.colAccentGreen)
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 6
                                    radius: 3
                                    color: window.colBgHighlight

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        radius: 3
                                        width: Math.max(4, parent.width * Math.min(1.0, Math.max(0.0, player.storageUsagePercent / 100.0)))
                                        color: player.storageUsagePercent > 90 ? "#E05D5D" : (player.storageUsagePercent > 75 ? "#F2994A" : window.colAccentGreen)

                                        Behavior on width {
                                            NumberAnimation { duration: 300; easing.type: Easing.OutCubic }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Карточка 2: Кеш обложек
                    Rectangle {
                        id: coversCacheCard
                        Layout.fillWidth: true
                        implicitHeight: coversCacheCol.implicitHeight + 24
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: coversCacheCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            // Заголовок карточки
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    width: 34
                                    height: 34
                                    radius: 8
                                    color: window.colAccentGreenDim

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "image"
                                        size: 16
                                        color: window.colAccentGreen
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Кеш обложек"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Занято на диске: " + player.coversCacheSizeMb.toFixed(1) + " МБ"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                            // Слайдер лимита кеша обложек (20 до 200 МБ)
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Лимит кеша обложек"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: "Лимит: " + Math.round(coversLimitSlider.value) + " МБ"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colAccentGreen
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Text { text: "20 МБ"; font.pixelSize: 10; color: window.colTextSubdued }

                                    Slider {
                                        id: coversLimitSlider
                                        Layout.fillWidth: true
                                        from: 20
                                        to: 200
                                        stepSize: 10
                                        value: player.coversCacheLimitMb > 0 ? player.coversCacheLimitMb : 50

                                        onMoved: {
                                            player.setCoversCacheLimitMb(Math.round(value))
                                        }

                                        background: Rectangle {
                                            x: coversLimitSlider.leftPadding
                                            y: coversLimitSlider.topPadding + coversLimitSlider.availableHeight / 2 - 2
                                            width: coversLimitSlider.availableWidth
                                            height: 4
                                            radius: 2
                                            color: window.colBgHighlight

                                            Rectangle {
                                                width: coversLimitSlider.visualPosition * parent.width
                                                height: parent.height
                                                color: window.colAccentGreen
                                                radius: 2
                                            }
                                        }

                                        handle: Rectangle {
                                            x: coversLimitSlider.leftPadding + coversLimitSlider.visualPosition * (coversLimitSlider.availableWidth - width)
                                            y: coversLimitSlider.topPadding + coversLimitSlider.availableHeight / 2 - height / 2
                                            width: coversLimitSlider.pressed ? 16 : 12
                                            height: width
                                            radius: width / 2
                                            color: "#FFFFFF"
                                            border.color: window.colAccentGreen
                                            border.width: coversLimitSlider.pressed ? 2 : 1
                                        }
                                    }

                                    Text { text: "200 МБ"; font.pixelSize: 10; color: window.colTextSubdued }
                                }
                            }

                            // Кнопка очистки кеша обложек
                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 8
                                color: clearCoversMa.pressed ? window.colAccentGreenDim : window.colBgHighlight
                                border.color: clearCoversMa.pressed ? window.colAccentGreen : window.colBorderShell

                                RowLayout {
                                    anchors.centerIn: parent
                                    spacing: 8

                                    ArgonIcon {
                                        name: "trash"
                                        size: 14
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Очистить обложки"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }
                                }

                                MouseArea {
                                    id: clearCoversMa
                                    anchors.fill: parent
                                    onClicked: {
                                        player.clearCoversCache()
                                        window.showToast("Кеш обложек очищен")
                                    }
                                }
                            }
                        }
                    }

                    // Карточка 3: Кеш аудиотреков
                    Rectangle {
                        id: audioCacheCard
                        Layout.fillWidth: true
                        implicitHeight: audioCacheCol.implicitHeight + 24
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        ColumnLayout {
                            id: audioCacheCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            // Заголовок карточки со свитчем
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    width: 34
                                    height: 34
                                    radius: 8
                                    color: player.isAudioCacheEnabled ? window.colAccentGreenDim : window.colBgHighlight

                                    ArgonIcon {
                                        anchors.centerIn: parent
                                        name: "music"
                                        size: 16
                                        color: player.isAudioCacheEnabled ? window.colAccentGreen : window.colTextSecondary
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: "Кеш аудиотреков"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Занято на диске: " + player.audioCacheSizeMb.toFixed(1) + " МБ"
                                        font.pixelSize: 11
                                        color: window.colTextSecondary
                                    }
                                }

                                Switch {
                                    checked: player.isAudioCacheEnabled
                                    onToggled: player.setAudioCacheEnabled(checked)
                                }
                            }

                            Text {
                                text: "Кешировать треки на диск"
                                font.pixelSize: 12
                                color: player.isAudioCacheEnabled ? window.colTextSecondary : window.colTextSubdued
                            }

                            // Настройки лимита кеша аудио (100 МБ до 2000 МБ / 2 ГБ)
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: player.isAudioCacheEnabled
                                spacing: 6

                                Rectangle { Layout.fillWidth: true; height: 1; color: window.colBorderInner }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Лимит кеша треков"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: "Лимит: " + (audioLimitSlider.value >= 1024 ? (audioLimitSlider.value / 1024).toFixed(1) + " ГБ" : Math.round(audioLimitSlider.value) + " МБ")
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colAccentGreen
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Text { text: "100 МБ"; font.pixelSize: 10; color: window.colTextSubdued }

                                    Slider {
                                        id: audioLimitSlider
                                        Layout.fillWidth: true
                                        from: 100
                                        to: 2000
                                        stepSize: 50
                                        value: player.audioCacheLimitMb > 0 ? player.audioCacheLimitMb : 300

                                        onMoved: {
                                            player.setAudioCacheLimitMb(Math.round(value))
                                        }

                                        background: Rectangle {
                                            x: audioLimitSlider.leftPadding
                                            y: audioLimitSlider.topPadding + audioLimitSlider.availableHeight / 2 - 2
                                            width: audioLimitSlider.availableWidth
                                            height: 4
                                            radius: 2
                                            color: window.colBgHighlight

                                            Rectangle {
                                                width: audioLimitSlider.visualPosition * parent.width
                                                height: parent.height
                                                color: window.colAccentGreen
                                                radius: 2
                                            }
                                        }

                                        handle: Rectangle {
                                            x: audioLimitSlider.leftPadding + audioLimitSlider.visualPosition * (audioLimitSlider.availableWidth - width)
                                            y: audioLimitSlider.topPadding + audioLimitSlider.availableHeight / 2 - height / 2
                                            width: audioLimitSlider.pressed ? 16 : 12
                                            height: width
                                            radius: width / 2
                                            color: "#FFFFFF"
                                            border.color: window.colAccentGreen
                                            border.width: audioLimitSlider.pressed ? 2 : 1
                                        }
                                    }

                                    Text { text: "2 ГБ"; font.pixelSize: 10; color: window.colTextSubdued }
                                }
                            }

                            // Кнопка очистки кеша треков
                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 8
                                color: clearAudioMa.pressed ? window.colAccentGreenDim : window.colBgHighlight
                                border.color: clearAudioMa.pressed ? window.colAccentGreen : window.colBorderShell

                                RowLayout {
                                    anchors.centerIn: parent
                                    spacing: 8

                                    ArgonIcon {
                                        name: "trash"
                                        size: 14
                                        color: window.colTextPrimary
                                    }

                                    Text {
                                        text: "Очистить треки"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: window.colTextPrimary
                                    }
                                }

                                MouseArea {
                                    id: clearAudioMa
                                    anchors.fill: parent
                                    onClicked: {
                                        player.clearAudioCache()
                                        window.showToast("Кеш треков очищен")
                                    }
                                }
                            }
                        }
                    }

                    // Секция 5: Система и Диагностика
                    Text {
                        text: "Система и Диагностика"
                        font.pixelSize: 14
                        font.bold: true
                        color: window.colTextSecondary
                        Layout.topMargin: 4
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 48
                        radius: 12
                        color: window.colBgSurfaceElevated
                        border.color: window.colBorderShell

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            ArgonIcon { name: "sliders"; size: 16; color: window.colTextSecondary }
                            Text { text: "Журнал логов приложения"; font.pixelSize: 13; font.bold: true; color: window.colTextPrimary; Layout.fillWidth: true }
                            Text { text: "Открыть →"; font.pixelSize: 12; color: window.colAccentGreen; font.bold: true }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: logsDialog.open()
                        }
                    }

                    Text {
                        text: "VKAudioPlayer v2.4 Native • C++20 / miniaudio / Qt6"
                        font.pixelSize: 11
                        font.family: "JetBrains Mono"
                        color: window.colTextSubdued
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 12
                        Layout.bottomMargin: 16
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // МИНИ-ПЛЕЕР (Плавающая панель над нижней навигацией)
        // ---------------------------------------------------------------------
        Rectangle {
            id: miniPlayerBar
            anchors.bottom: bottomNavBar.top
            anchors.bottomMargin: 8
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.rightMargin: 8
            height: 58
            radius: 12
            color: window.colBgSurfaceElevated
            border.color: window.colBorderShell
            z: 20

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
                NumberAnimation {
                    target: miniPlayerBar
                    property: "dragOffsetY"
                    to: miniPlayerBar.height + 30
                    duration: 220
                    easing.type: Easing.OutQuad
                }
                NumberAnimation {
                    target: miniPlayerBar
                    property: "animOpacity"
                    to: 0.0
                    duration: 200
                    easing.type: Easing.OutQuad
                }
                onFinished: {
                    if (player && typeof player.stop === "function") {
                        player.stop()
                    } else if (player) {
                        player.pause()
                    }
                    miniPlayerBar.isDismissed = true
                    miniPlayerBar.dragOffsetY = 0
                    miniPlayerBar.animOpacity = 1.0
                    miniPlayerBar.isDragging = false
                }
            }

            ParallelAnimation {
                id: bounceBackAnim
                running: false
                NumberAnimation {
                    target: miniPlayerBar
                    property: "dragOffsetY"
                    to: 0
                    duration: 240
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.2
                }
                NumberAnimation {
                    target: miniPlayerBar
                    property: "animOpacity"
                    to: 1.0
                    duration: 180
                    easing.type: Easing.OutQuad
                }
                onFinished: {
                    miniPlayerBar.isDragging = false
                }
            }

            // Верхний тонкий прогресс-бар трека
            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 2
                radius: 1
                color: "#1AFFFFFF"

                Rectangle {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    width: parent.width * (player.durationMs > 0 ? (player.positionMs / player.durationMs) : 0)
                    color: window.colAccentActive
                    radius: 1
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 10
                spacing: 10

                // Обложка в мини-плеере с бейджем источника
                Rectangle {
                    width: 42
                    height: 42
                    radius: 8
                    color: window.colBgHighlight
                    border.color: window.colBorderInner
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

                    Item {
                        anchors.centerIn: parent
                        visible: !miniCoverImg.visible
                        width: 20
                        height: 20

                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "disc"
                            size: 18
                            color: "#3A3A48"
                        }
                    }

                    SourceBadge {
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        anchors.margins: 2
                        sourceName: player.currentTrackSource
                        badgeSize: 10
                    }
                }

                // Название и артист
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: player.currentTitle !== "" ? player.currentTitle : "Не играет"
                        font.pixelSize: 13
                        font.bold: true
                        color: window.colTextPrimary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: player.currentArtist !== "" ? player.currentArtist : "Нажмите для открытия плеера"
                        font.pixelSize: 11
                        color: window.colTextSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                // Кнопка Лайк
                Rectangle {
                    width: 32
                    height: 32
                    radius: 16
                    color: "transparent"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: player.isCurrentFavorite ? "heart-fill" : "heart"
                        size: 16
                        color: player.isCurrentFavorite ? window.colAccentActive : window.colTextSubdued
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            player.triggerHaptic()
                            player.toggleCurrentFavorite()
                        }
                    }
                }

                // Кнопка Предыдущий трек
                Rectangle {
                    width: 32
                    height: 32
                    radius: 16
                    color: "transparent"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "prev"
                        size: 14
                        color: window.colTextPrimary
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            player.triggerHaptic()
                            player.prevTrack()
                        }
                    }
                }

                // Кнопка Play/Pause
                Rectangle {
                    width: 36
                    height: 36
                    radius: 18
                    color: window.colAccentActive

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: player.isPlaying ? "pause" : "play"
                        size: 16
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

                // Кнопка Следующий трек
                Rectangle {
                    width: 32
                    height: 32
                    radius: 16
                    color: "transparent"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "next"
                        size: 14
                        color: window.colTextPrimary
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            player.triggerHaptic()
                            player.nextTrack()
                        }
                    }
                }
            }

            // Жест свайпа вниз для закрытия плеера и тап для открытия NowPlayingSheet
            MouseArea {
                id: miniPlayerGestureArea
                anchors.fill: parent
                anchors.rightMargin: 175 // Не блокирует кнопки управления мини-плеера (Like, Prev, Play/Pause, Next)
                preventStealing: true
                cursorShape: Qt.PointingHandCursor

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
                    if (Math.abs(deltaY) > 5) {
                        miniPlayerBar.isDragging = true
                    }
                    if (deltaY > 0) {
                        // Плавное следование за пальцем
                        miniPlayerBar.dragOffsetY = deltaY
                        // Плавное затухание прозрачности при свайпе вниз
                        miniPlayerBar.animOpacity = Math.max(0.2, 1.0 - (deltaY / (miniPlayerBar.height * 2.0)))
                    } else {
                        // Резиновое сопротивление при свайпе вверх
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
                        // Обычный клик/тап без значительного смещения
                        if (!miniPlayerBar.isDragging && Math.abs(deltaY) < 10 && duration < 500) {
                            nowPlayingSheet.open()
                        }
                    }
                }

                onCanceled: function() {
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
        // НИЖНЯЯ ПАНЕЛЬ НАВИГАЦИИ (5 ЧИСТЫХ ИКОНОК БЕЗ ПОДПИСЕЙ И ЭМОДЗИ)
        // ---------------------------------------------------------------------
        Rectangle {
            id: bottomNavBar
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 60
            color: window.colBgBase
            z: 20

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: window.colBorderInner
            }

            RowLayout {
                anchors.fill: parent
                spacing: 0

                // 1. Главная (Home)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        ArgonIcon {
                            name: "home"
                            size: 20
                            color: window.currentTab === 0 ? window.colAccentActive : window.colTextSubdued
                        }

                        // Индикатор активной вкладки
                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            color: window.colAccentActive
                            visible: window.currentTab === 0
                            Layout.alignment: Qt.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.currentTab = 0
                    }
                }

                // 2. Поиск (Search)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        ArgonIcon {
                            name: "search"
                            size: 20
                            color: window.currentTab === 1 ? window.colAccentActive : window.colTextSubdued
                        }

                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            color: window.colAccentActive
                            visible: window.currentTab === 1
                            Layout.alignment: Qt.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.activateSearchTab()
                    }
                }

                // 3. Распознавание (Shazam / Radar)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        ArgonIcon {
                            name: "radar"
                            size: 22
                            color: window.currentTab === 2 ? window.colAccentActive : window.colTextSubdued
                        }

                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            color: window.colAccentActive
                            visible: window.currentTab === 2
                            Layout.alignment: Qt.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.currentTab = 2
                    }
                }

                // 4. Медиатека (Library)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        ArgonIcon {
                            name: "library"
                            size: 20
                            color: window.currentTab === 3 ? window.colAccentActive : window.colTextSubdued
                        }

                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            color: window.colAccentActive
                            visible: window.currentTab === 3
                            Layout.alignment: Qt.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.currentTab = 3
                    }
                }

                // 5. Настройки (Settings)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: 4

                        ArgonIcon {
                            name: "settings"
                            size: 20
                            color: window.currentTab === 4 ? window.colAccentActive : window.colTextSubdued
                        }

                        Rectangle {
                            width: 4
                            height: 4
                            radius: 2
                            color: window.colAccentActive
                            visible: window.currentTab === 4
                            Layout.alignment: Qt.AlignHCenter
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: window.currentTab = 4
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // ВЫПАДАЮЩЕЕ МЕНЮ ИСТОЧНИКОВ (Source Dropdown Menu)
    // -------------------------------------------------------------------------
    Popup {
        id: sourceDropdownMenu
        x: window.width - width - 16
        y: 52
        width: 190
        padding: 6
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            color: window.colBgSurfaceElevated
            radius: 12
            border.color: window.colBorderShell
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
                    Layout.fillWidth: true
                    height: 38
                    radius: 8
                    color: itemMouse.pressed ? window.colBgHighlight : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8

                        SourceBadge {
                            sourceName: modelData.id
                            badgeSize: 16
                        }

                        Text {
                            text: modelData.name
                            font.pixelSize: 12
                            font.bold: (window.currentTab === 0 ? window.activeSourceFilter : player.searchSource) === modelData.id
                            color: (window.currentTab === 0 ? window.activeSourceFilter : player.searchSource) === modelData.id ? window.colAccentActive : window.colTextPrimary
                            Layout.fillWidth: true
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
                            }
                            sourceDropdownMenu.close()
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // КОНТЕКСТНОЕ МЕНЮ ДЕЙСТВИЙ С ТРЕКОМ (•••)
    // -------------------------------------------------------------------------
    TrackActionSheet {
        id: trackActionSheet

        onPlayRequested: function(index) {
            if (index >= 0) {
                player.playTrackAtIndex(index)
            } else {
                player.play()
            }
        }
        onFavoriteToggled: function(index, isLibrary) {
            if (index >= 0) {
                if (isLibrary) {
                    player.removeTrackFromFavorites(index)
                } else {
                    player.addTrackToFavorites(index)
                }
            } else {
                player.toggleCurrentFavorite()
            }
        }
        onDownloadRequested: function(index) {
            if (index >= 0) {
                player.downloadTrack(index)
            } else {
                player.downloadCurrentTrack()
            }
        }
        onQueueToggled: function(index) {
            if (index >= 0) {
                if (player.isTrackInQueue(index)) {
                    player.removeTrackFromQueue(index)
                    window.showToast("Удалено из очереди")
                } else {
                    player.addTrackToQueue(index)
                    window.showToast("Добавлено в очередь")
                }
            }
        }
        onAddToPlaylistRequested: function(index) {
            window.selectedTrackIndex = index
            addToPlaylistDialog.open()
        }
        onGoToAlbumRequested: function(index, title, artist) {
            var src = (index >= 0) ? player.getTrackSource(index) : player.currentTrackSource
            player.openAlbum(title, artist, src)
            subScreen.title = title
            subScreen.subtitle = artist + " • Альбом (" + src + ")"
            subScreen.viewMode = "tracks"
            subScreen.isOpen = true
        }
    }

    // -------------------------------------------------------------------------
    // ДИАЛОГ: СОЗДАНИЕ НОВОГО ПЛЕЙЛИСТА
    // -------------------------------------------------------------------------
    Dialog {
        id: createPlaylistDialog
        x: parent ? ((parent.width - width) / 2) : 0
        y: parent ? ((parent.height - height) / 2) : 0
        width: parent ? Math.min(parent.width * 0.85, 340) : 320
        height: crPlCol.implicitHeight + 32
        padding: 0
        z: 1000
        modal: true
        focus: true

        background: Rectangle {
            color: window.colBgSurfaceElevated
            radius: 12
            border.color: window.colBorderShell
        }

        ColumnLayout {
            id: crPlCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            Text {
                text: "Создать плейлист"
                font.pixelSize: 16
                font.bold: true
                color: window.colTextPrimary
            }

            Rectangle {
                Layout.fillWidth: true
                height: 38
                radius: 8
                color: window.colBgHighlight

                TextField {
                    id: newPlInput
                    anchors.fill: parent
                    anchors.margins: 8
                    placeholderText: "Название плейлиста"
                    placeholderTextColor: window.colTextSubdued
                    color: window.colTextPrimary
                    font.pixelSize: 13
                    background: Item {}
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    Layout.fillWidth: true
                    height: 34
                    radius: 8
                    color: window.colBgHighlight

                    Text {
                        anchors.centerIn: parent
                        text: "Отмена"
                        font.pixelSize: 12
                        color: window.colTextSecondary
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: createPlaylistDialog.close()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 34
                    radius: 8
                    color: window.colAccentActive

                    Text {
                        anchors.centerIn: parent
                        text: "Создать"
                        font.pixelSize: 12
                        font.bold: true
                        color: "#09090C"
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
    // ДИАЛОГ: ДОБАВИТЬ ТРЕК В ПЛЕЙЛИСТ
    // -------------------------------------------------------------------------
    Dialog {
        id: addToPlaylistDialog
        x: parent ? ((parent.width - width) / 2) : 0
        y: parent ? ((parent.height - height) / 2) : 0
        width: parent ? Math.min(parent.width * 0.85, 340) : 320
        height: addPlCol.implicitHeight + 32
        padding: 0
        z: 1000
        modal: true
        focus: true

        background: Rectangle {
            color: window.colBgSurfaceElevated
            radius: 12
            border.color: window.colBorderShell
        }

        ColumnLayout {
            id: addPlCol
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            Text {
                text: "Выберите плейлист"
                font.pixelSize: 16
                font.bold: true
                color: window.colTextPrimary
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(200, count * 42)
                model: player.customPlaylists
                clip: true

                delegate: Rectangle {
                    width: parent.width
                    height: 38
                    radius: 6
                    color: plItemM.pressed ? window.colBgHighlight : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        spacing: 8
                        ArgonIcon { name: "queue"; size: 14; color: window.colAccentGreen }
                        Text { text: modelData; font.pixelSize: 13; color: window.colTextPrimary; Layout.fillWidth: true; elide: Text.ElideRight }
                    }

                    MouseArea {
                        id: plItemM
                        anchors.fill: parent
                        onClicked: {
                            player.addTrackToPlaylist(modelData, window.selectedTrackIndex)
                            addToPlaylistDialog.close()
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 34
                radius: 8
                color: window.colBgHighlight

                Text {
                    anchors.centerIn: parent
                    text: "Закрыть"
                    font.pixelSize: 12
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
    // ВСТРОЕННЫЕ ЛИСТЫ И ДИАЛОГИ (NowPlaying, Auth, Logs, WebView, EQ, Sort, NetworkPlaylist, Toast)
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
            trackActionSheet.trackTitle = player.currentTitle
            trackActionSheet.trackArtist = player.currentArtist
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
            player.importNetworkPlaylist(url)
            window.showToast("Импорт: " + url)
        }
    }

    Toast {
        id: toastItem
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 140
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

    Connections {
        target: player
        function onAuthDialogOpenChanged(open) {
            if (open) authDialog.open()
            else authDialog.close()
        }
        function onStatusMessageChanged(msg) {
            if (msg && msg !== "") {
                if (msg.indexOf("[VK] Проверка") === 0 || 
                    msg.indexOf("[YouTube] Сессия") === 0 || 
                    msg.indexOf("[SoundCloud] Проверка") === 0) {
                    return;
                }
                window.showToast(msg)
            }
        }
    }

    // Полноценный выбор любого цвета для 3 объектов интерфейса
    ColorPickerSheet {
        id: colorPickerSheet
        anchors.fill: parent
        z: 300

        property string currentTargetKey: "accent"

        onColorAccepted: function(hexColor) {
            if (currentTargetKey === "base") {
                player.themeBaseColor = hexColor
                player.setThemeBaseColor(hexColor)
                window.showToast("Основной фон изменен: " + hexColor)
            } else if (currentTargetKey === "surface") {
                player.themeSurfaceColor = hexColor
                player.setThemeSurfaceColor(hexColor)
                window.showToast("Цвет блоков изменен: " + hexColor)
            } else if (currentTargetKey === "accent") {
                player.themeAccentColor = hexColor
                player.setThemeAccentColor(hexColor)
                window.showToast("Цвет акцента изменен: " + hexColor)
            }
        }
    }
}
