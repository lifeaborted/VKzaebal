import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: authPopup
    anchors.centerIn: parent
    width: Math.min(parent.width * 0.92, 420)
    height: Math.min(parent.height * 0.88, 640)
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle {
        color: "#99000000"
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "scale"; from: 0.92; to: 1.0; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 200 }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "scale"; from: 1.0; to: 0.94; duration: 160; easing.type: Easing.InCubic }
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 150 }
        }
    }

    background: Rectangle {
        color: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#16161D"
        radius: 20
        border.color: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#2A2A38"
        border.width: 1
        clip: true

        // Subtle gradient highlight at top for polished glassmorphic feel
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 110
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.04) }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }
    }

    property int vkAuthMode: 0 // 0 = По логину и паролю, 1 = По токену
    property string targetService: "VK"
    property bool spotifyDisclaimerAccepted: false

    readonly property string effectiveService: {
        if (targetService && targetService !== "" && targetService !== "All") return targetService;
        if (player && player.currentSource && player.currentSource !== "" && player.currentSource !== "All") return player.currentSource;
        return "VK";
    }

    function wcagContrastText(c) {
        var col = Qt.color(c)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        var lum = 0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)
        return lum > 0.1855 ? "#09090C" : "#FFFFFF"
    }

    readonly property string serviceDisplayName: {
        switch (effectiveService) {
            case "VK": return "ВКонтакте"
            case "Yandex": return "Яндекс Музыка"
            case "SoundCloud": return "SoundCloud"
            case "YouTube": return "YouTube Music"
            case "Spotify": return "Spotify"
            default: return effectiveService
        }
    }

    readonly property color brandColor: {
        switch (effectiveService) {
            case "VK": return "#2787F5";
            case "Yandex": return "#FFCC00";
            case "SoundCloud": return "#FF5500";
            case "YouTube": return "#FF3333";
            case "Spotify": return "#1DB954";
            default: return (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881";
        }
    }

    readonly property bool isServiceAuthorized: {
        var _vk = player ? player.isVkAuthorized : false;
        var _sc = player ? player.isSoundCloudAuthorized : false;
        var _ya = player ? player.isYandexAuthorized : false;
        var _yt = player ? player.isYouTubeAuthorized : false;
        var _sp = player ? player.isSpotifyAuthorized : false;
        var _auth = player ? player.isAuthorized : false;
        return (typeof player !== "undefined" && player && effectiveService) ? player.isSourceAuthorized(effectiveService) : false;
    }

    function openForService(serviceName) {
        targetService = (serviceName && serviceName !== "All") ? serviceName : "VK"
        if (player && player.currentSource !== targetService) {
            player.switchSource(targetService)
        }
        open()
    }

    onClosed: {
        if (player && (player.authStep === "authenticating" || player.authStep === "need_code" || player.authStep === "need_captcha")) {
            player.cancelAuth()
        }
    }

    // =========================================================================
    // Внутренние компоненты Argon для полей ввода и кнопок
    // =========================================================================
    component ArgonInputField: Rectangle {
        id: fieldRoot
        property alias text: innerInput.text
        property string placeholderText: ""
        property string leftIconName: ""
        property bool isPassword: false
        property bool showPasswordToggle: false
        property var inputMethodHints: Qt.ImhNone
        property alias innerField: innerInput
        signal accepted()

        property bool showPassword: false

        Layout.fillWidth: true
        height: 46
        radius: 12
        color: "#121218"
        border.width: 1
        border.color: innerInput.activeFocus ? authPopup.brandColor : (typeof window !== "undefined" && window.colBorderInner ? window.colBorderInner : "#242432")

        Behavior on border.color {
            ColorAnimation { duration: 150 }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            spacing: 10

            ArgonIcon {
                visible: fieldRoot.leftIconName !== ""
                name: fieldRoot.leftIconName
                size: 18
                color: innerInput.activeFocus ? authPopup.brandColor : "#6B7280"
                Layout.alignment: Qt.AlignVCenter
            }

            TextField {
                id: innerInput
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: TextInput.AlignVCenter
                background: null
                color: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#FFFFFF"
                placeholderText: fieldRoot.placeholderText
                placeholderTextColor: "#5C5C66"
                font.pixelSize: 14
                selectionColor: authPopup.brandColor
                selectedTextColor: authPopup.wcagContrastText(authPopup.brandColor)
                echoMode: (fieldRoot.isPassword && !fieldRoot.showPassword) ? TextInput.Password : TextInput.Normal
                inputMethodHints: fieldRoot.inputMethodHints
                onAccepted: fieldRoot.accepted()
            }

            // Кнопка очистки текста
            Rectangle {
                visible: innerInput.text.length > 0 && !fieldRoot.isPassword
                width: 24
                height: 24
                radius: 12
                color: clearMouse.containsMouse ? "#2E2E38" : "transparent"
                Layout.alignment: Qt.AlignVCenter

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "x"
                    size: 12
                    color: clearMouse.containsMouse ? "#FFFFFF" : "#6B7280"
                }

                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        innerInput.text = ""
                        innerInput.forceActiveFocus()
                    }
                }
            }

            // Кнопка показа/скрытия пароля
            Rectangle {
                visible: fieldRoot.isPassword
                width: 26
                height: 26
                radius: 13
                color: eyeMouse.containsMouse ? "#2E2E38" : "transparent"
                Layout.alignment: Qt.AlignVCenter

                ArgonIcon {
                    anchors.centerIn: parent
                    name: fieldRoot.showPassword ? "eye" : "eye-off"
                    size: 16
                    color: fieldRoot.showPassword ? authPopup.brandColor : (eyeMouse.containsMouse ? "#FFFFFF" : "#6B7280")
                }

                MouseArea {
                    id: eyeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: fieldRoot.showPassword = !fieldRoot.showPassword
                }
            }
        }
    }

    component ArgonActionButton: Button {
        id: btnRoot
        property color btnColor: authPopup.brandColor
        property color textColor: authPopup.wcagContrastText(btnColor)
        property string iconName: ""
        property bool isSecondary: false

        Layout.fillWidth: true
        implicitHeight: 46

        background: Rectangle {
            radius: 12
            color: !btnRoot.enabled ? "#1E1E26" :
                   btnRoot.isSecondary ? (btnRoot.down ? "#2C2C36" : (btnRoot.hovered ? "#242430" : "#1A1A22")) :
                   (btnRoot.down ? Qt.darker(btnRoot.btnColor, 1.25) : (btnRoot.hovered ? Qt.lighter(btnRoot.btnColor, 1.08) : btnRoot.btnColor))
            border.width: btnRoot.isSecondary ? 1 : 0
            border.color: !btnRoot.enabled ? "transparent" : (btnRoot.isSecondary ? (btnRoot.hovered ? btnRoot.btnColor : "#2E2E3A") : "transparent")

            Behavior on color { ColorAnimation { duration: 120 } }
        }

        contentItem: RowLayout {
            spacing: 8
            anchors.centerIn: parent

            ArgonIcon {
                visible: btnRoot.iconName !== ""
                name: btnRoot.iconName
                size: 18
                color: !btnRoot.enabled ? "#555560" : (btnRoot.isSecondary ? btnRoot.btnColor : btnRoot.textColor)
            }

            Text {
                text: btnRoot.text
                font.bold: true
                font.pixelSize: 14
                color: !btnRoot.enabled ? "#555560" : (btnRoot.isSecondary ? (btnRoot.hovered ? "#FFFFFF" : btnRoot.btnColor) : btnRoot.textColor)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    // =========================================================================
    // Основной макет
    // =========================================================================
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 12

        // =====================================================================
        // Row 1: Заголовок, значок сервиса и круглая кнопка закрытия
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            SourceBadge {
                sourceName: authPopup.effectiveService
                badgeSize: 22
            }

            Text {
                text: "Авторизация: " + authPopup.serviceDisplayName
                font.pixelSize: 18
                font.bold: true
                color: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#FFFFFF"
                Layout.fillWidth: true
                elide: Text.ElideRight
            }

            Rectangle {
                width: 32
                height: 32
                radius: 16
                color: closeMouse.containsMouse ? "#2E2E38" : "#202028"
                border.color: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#2A2A38"
                border.width: 1

                ArgonIcon {
                    anchors.centerIn: parent
                    name: "x"
                    size: 14
                    color: closeMouse.containsMouse ? "#FFFFFF" : "#9E9EA8"
                }

                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        player.cancelAuth()
                        authPopup.close()
                    }
                }
            }
        }

        // =====================================================================
        // Статус текущей авторизации сервиса
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            height: 48
            radius: 12
            color: authPopup.isServiceAuthorized ? "#143825" : "#332412"
            border.color: authPopup.isServiceAuthorized ? "#28A745" : "#D97706"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 10

                ArgonIcon {
                    name: authPopup.isServiceAuthorized ? "check" : "alert-triangle"
                    size: 18
                    color: authPopup.isServiceAuthorized ? "#28A745" : "#F59E0B"
                }

                ColumnLayout {
                    spacing: 1
                    Layout.fillWidth: true

                    Text {
                        text: authPopup.isServiceAuthorized ? "Авторизован" : "Требуется авторизация"
                        font.pixelSize: 13
                        font.bold: true
                        color: authPopup.isServiceAuthorized ? "#4ADE80" : "#FBBF24"
                    }

                    Text {
                        text: authPopup.isServiceAuthorized ? "Синхронизация треков активна" : "Войдите для доступа к личной медиатеке"
                        font.pixelSize: 10
                        color: authPopup.isServiceAuthorized ? "#86EFAC" : "#FCD34D"
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                // Sleek red logout button
                Button {
                    visible: authPopup.isServiceAuthorized
                    implicitHeight: 32
                    padding: 8
                    onClicked: player.logout(authPopup.effectiveService)
                    background: Rectangle {
                        radius: 8
                        color: parent.down ? "#451B1E" : (parent.hovered ? "#361619" : "#261214")
                        border.color: "#EF4444"
                        border.width: 1
                    }
                    contentItem: RowLayout {
                        spacing: 5
                        ArgonIcon {
                            name: "log-out"
                            size: 13
                            color: "#EF4444"
                        }
                        Text {
                            text: "Выйти"
                            color: "#EF4444"
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                }
            }
        }

        // =====================================================================
        // Плашка процесса входа (BusyIndicator + Статус)
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: authProgCol.implicitHeight + 20
            radius: 12
            visible: player && player.authStep === "authenticating"
            color: "#111D30"
            border.color: "#2563EB"
            border.width: 1

            RowLayout {
                id: authProgCol
                anchors.fill: parent
                anchors.margins: 10
                spacing: 10

                BusyIndicator {
                    running: player && player.authStep === "authenticating"
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true

                    Text {
                        text: "Выполняется вход..."
                        font.bold: true
                        font.pixelSize: 12
                        color: "#60A5FA"
                    }

                    Text {
                        text: (player && player.authStatusMessage !== "") ? player.authStatusMessage : "Проверка учетных данных"
                        font.pixelSize: 12
                        color: "#BFDBFE"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }

                Rectangle {
                    width: 26
                    height: 26
                    radius: 13
                    color: cancelAuthArea.containsMouse ? "#1E2D48" : "transparent"
                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "x"
                        size: 14
                        color: "#93C5FD"
                    }
                    MouseArea {
                        id: cancelAuthArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: player.cancelAuth()
                    }
                }
            }
        }

        // =====================================================================
        // Плашка ошибки авторизации (с сообщением и кнопкой сброса)
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: errCol.implicitHeight + 20
            radius: 12
            visible: player && (player.authStep === "error" || (player.authError && player.authError !== "" && !authPopup.isServiceAuthorized))
            color: "#2E1416"
            border.color: "#DC3545"
            border.width: 1

            ColumnLayout {
                id: errCol
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    ArgonIcon {
                        name: "alert-triangle"
                        size: 16
                        color: "#EF4444"
                    }

                    Text {
                        text: "Ошибка авторизации"
                        font.bold: true
                        font.pixelSize: 13
                        color: "#EF4444"
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        width: 24
                        height: 24
                        radius: 12
                        color: cancelErrArea.containsMouse ? "#451B1E" : "transparent"
                        ArgonIcon {
                            anchors.centerIn: parent
                            name: "x"
                            size: 12
                            color: "#EF4444"
                        }
                        MouseArea {
                            id: cancelErrArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: player.cancelAuth()
                        }
                    }
                }

                Text {
                    text: (player && player.authError !== "") ? player.authError : "Не удалось выполнить авторизацию. Проверьте данные и повторите попытку."
                    font.pixelSize: 12
                    color: "#FCA5A5"
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }

        // =====================================================================
        // Прокручиваемая область формы входа
        // =====================================================================
        ScrollView {
            id: scrollContainer
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal: ScrollBar { visible: false; policy: ScrollBar.AlwaysOff }
            ScrollBar.vertical: ScrollBar { visible: false; policy: ScrollBar.AlwaysOff }

            ColumnLayout {
                width: scrollContainer.availableWidth
                spacing: 14

                // =============================================================
                // 1. ФОРМА ВХОДА VKONTAKTE
                // =============================================================
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: authPopup.effectiveService === "VK"

                    // Переключатель режима: Логин и пароль / По токену
                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        radius: 10
                        color: "#121218"
                        border.color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432"
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 3
                            spacing: 4

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 8
                                color: vkAuthMode === 0 ? "#2787F5" : "transparent"

                                Text {
                                    anchors.centerIn: parent
                                    text: "Логин и пароль"
                                    font.pixelSize: 13
                                    font.bold: vkAuthMode === 0
                                    color: vkAuthMode === 0 ? "#FFFFFF" : "#9E9EA8"
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: vkAuthMode = 0
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 8
                                color: vkAuthMode === 1 ? "#2787F5" : "transparent"

                                Text {
                                    anchors.centerIn: parent
                                    text: "По токену"
                                    font.pixelSize: 13
                                    font.bold: vkAuthMode === 1
                                    color: vkAuthMode === 1 ? "#FFFFFF" : "#9E9EA8"
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: vkAuthMode = 1
                                }
                            }
                        }
                    }

                    // --- Режим 1: По логину и паролю (нативный VK ID) ---
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: vkAuthMode === 0

                        // Шаг: Запрос кода 2FA / SMS
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: player && player.authStep === "need_code"

                            Text {
                                text: "Двухфакторная аутентификация"
                                font.pixelSize: 14
                                font.bold: true
                                color: "#FFFFFF"
                            }

                            Text {
                                text: "Введите код подтверждения (SMS / Push / Authenticator):"
                                font.pixelSize: 12
                                color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                            }

                            ArgonInputField {
                                id: vkCodeField
                                leftIconName: "shield"
                                placeholderText: "Введите 6-значный код"
                                inputMethodHints: Qt.ImhDigitsOnly
                                onAccepted: {
                                    if (text.trim().length > 0) player.submitVkCode(text.trim())
                                }
                            }

                            ArgonActionButton {
                                text: "Подтвердить код"
                                iconName: "check"
                                enabled: vkCodeField.text.trim().length > 0
                                onClicked: player.submitVkCode(vkCodeField.text.trim())
                            }
                        }

                        // Шаг: Запрос капчи
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: player && player.authStep === "need_captcha"

                            Text {
                                text: "Проверка безопасности"
                                font.pixelSize: 14
                                font.bold: true
                                color: "#FFFFFF"
                            }

                            Text {
                                text: "Введите символы с картинки:"
                                font.pixelSize: 12
                                color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                            }

                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 220
                                Layout.preferredHeight: 76
                                radius: 10
                                color: "#121218"
                                border.color: "#2E2E3A"
                                border.width: 1
                                clip: true

                                Image {
                                    anchors.centerIn: parent
                                    source: player ? player.authCaptchaImg : ""
                                    height: 70
                                    width: 210
                                    fillMode: Image.PreserveAspectFit
                                }
                            }

                            ArgonInputField {
                                id: vkCaptchaField
                                leftIconName: "image"
                                placeholderText: "Текст с картинки"
                                onAccepted: {
                                    if (text.trim().length > 0) player.submitVkCaptcha(text.trim())
                                }
                            }

                            ArgonActionButton {
                                text: "Отправить капчу"
                                iconName: "check"
                                enabled: vkCaptchaField.text.trim().length > 0
                                onClicked: player.submitVkCaptcha(vkCaptchaField.text.trim())
                            }
                        }

                        // Шаг: Запрос пароля отдельно (need_password)
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            visible: player && player.authStep === "need_password"

                            Text {
                                text: "Ввод пароля"
                                font.pixelSize: 14
                                font.bold: true
                                color: "#FFFFFF"
                            }

                            Text {
                                text: "Введите пароль от вашей учетной записи VK ID:"
                                font.pixelSize: 12
                                color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                            }

                            ArgonInputField {
                                id: vkPasswordOnlyField
                                leftIconName: "lock"
                                placeholderText: "Пароль от аккаунта VK"
                                isPassword: true
                                onAccepted: {
                                    if (text.length > 0) player.submitVkPassword(text)
                                }
                            }

                            ArgonActionButton {
                                text: "Подтвердить пароль"
                                iconName: "lock"
                                enabled: vkPasswordOnlyField.text.length > 0
                                onClicked: player.submitVkPassword(vkPasswordOnlyField.text)
                            }
                        }

                        // Шаг: Обычный ввод логина и пароля
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            visible: !player || (player.authStep !== "need_code" && player.authStep !== "need_captcha" && player.authStep !== "need_password")

                            Text {
                                text: "Телефон или Email:"
                                font.pixelSize: 12
                                font.bold: true
                                color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                            }

                            ArgonInputField {
                                id: vkLoginField
                                leftIconName: "user"
                                placeholderText: "+7 (999) 123-45-67 или email@domain.ru"
                                inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhDialableCharactersOnly
                                onAccepted: vkPasswordField.innerField.forceActiveFocus()
                            }

                            Text {
                                text: "Пароль от аккаунта:"
                                font.pixelSize: 12
                                font.bold: true
                                color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                            }

                            ArgonInputField {
                                id: vkPasswordField
                                leftIconName: "lock"
                                placeholderText: "Пароль от аккаунта VK"
                                isPassword: true
                                onAccepted: {
                                    if (vkLoginField.text.trim().length > 0) {
                                        player.startVkLogin(vkLoginField.text.trim(), vkPasswordField.text)
                                    }
                                }
                            }

                            ArgonActionButton {
                                Layout.topMargin: 4
                                text: (player && player.authStep === "authenticating") ? "Выполняется вход..." : "Войти в ВКонтакте"
                                enabled: vkLoginField.text.trim().length > 0 && (!player || player.authStep !== "authenticating")
                                onClicked: player.startVkLogin(vkLoginField.text.trim(), vkPasswordField.text)
                            }
                        }
                    }

                    // --- Режим 2: По токену ---
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        visible: vkAuthMode === 1

                        Text {
                            text: "Access Token (Kate Mobile / VK Admin / OAuth):"
                            font.pixelSize: 12
                            font.bold: true
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }

                        ArgonInputField {
                            id: vkTokenField
                            leftIconName: "key"
                            placeholderText: "vk1.a... или токен приложения"
                            onAccepted: vkSecretField.innerField.forceActiveFocus()
                        }

                        Text {
                            text: "Secret (необязательно):"
                            font.pixelSize: 12
                            font.bold: true
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }

                        ArgonInputField {
                            id: vkSecretField
                            leftIconName: "lock"
                            placeholderText: "Секретный ключ (если требуется)"
                            onAccepted: {
                                if (vkTokenField.text.trim().length > 0) {
                                    player.saveToken("VK", vkTokenField.text.trim(), vkSecretField.text.trim())
                                }
                            }
                        }

                        ArgonActionButton {
                            Layout.topMargin: 4
                            text: "Сохранить токен VK"
                            iconName: "check"
                            enabled: vkTokenField.text.trim().length > 0
                            onClicked: player.saveToken("VK", vkTokenField.text.trim(), vkSecretField.text.trim())
                        }
                    }
                }

                // =============================================================
                // 2. ФОРМА ВХОДА YANDEX
                // =============================================================
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: authPopup.effectiveService === "Yandex"

                    // Service Name on one line
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: "Яндекс Музыка"
                            font.pixelSize: 15
                            font.bold: true
                            color: "#FFFFFF"
                        }

                        Text {
                            text: "Быстрый вход через браузер или сохранение токена"
                            font.pixelSize: 12
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }
                    }

                    // Action button on the subsequent row
                    ArgonActionButton {
                        text: "Войти через Яндекс ID (WebView)"
                        iconName: "globe"
                        btnColor: "#FFCC00"
                        textColor: "#121218"
                        onClicked: {
                            authPopup.close()
                            player.startWebViewAuth("Yandex")
                        }
                    }

                    Text {
                        text: "Откроется окно входа Яндекс. Браузерный перехватчик автоматически сохранит ваш OAuth-токен."
                        font.pixelSize: 11
                        color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }

                    // Divider with "ИЛИ"
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        spacing: 10

                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                        Text { text: "ИЛИ РУЧНОЙ ВВОД"; font.pixelSize: 10; font.bold: true; color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66" }
                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                    }

                    Text {
                        text: "OAuth-токен Яндекса (y0_...):"
                        font.pixelSize: 12
                        font.bold: true
                        color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                    }

                    ArgonInputField {
                        id: yaTokenField
                        leftIconName: "key"
                        placeholderText: "y0_AQAAA..."
                        onAccepted: {
                            if (text.trim().length > 0) player.saveToken("Yandex", text.trim())
                        }
                    }

                    ArgonActionButton {
                        text: "Сохранить токен Яндекс"
                        isSecondary: true
                        btnColor: "#FFCC00"
                        enabled: yaTokenField.text.trim().length > 0
                        onClicked: player.saveToken("Yandex", yaTokenField.text.trim())
                    }
                }

                // =============================================================
                // 3. ФОРМА ВХОДА SOUNDCLOUD
                // =============================================================
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: authPopup.effectiveService === "SoundCloud"

                    // Service Name on one line
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: "SoundCloud"
                            font.pixelSize: 15
                            font.bold: true
                            color: "#FFFFFF"
                        }

                        Text {
                            text: "Авторизация через веб-браузер или ввод токена сессии"
                            font.pixelSize: 12
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }
                    }

                    // Action button on the subsequent row
                    ArgonActionButton {
                        text: "Войти в SoundCloud (WebView)"
                        iconName: "globe"
                        btnColor: "#FF5500"
                        textColor: "#FFFFFF"
                        onClicked: {
                            authPopup.close()
                            player.startWebViewAuth("SoundCloud")
                        }
                    }

                    Text {
                        text: "Откроется окно входа SoundCloud. Токен сессии (oauth_token) будет перехвачен автоматически."
                        font.pixelSize: 11
                        color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }

                    // Divider with "ИЛИ"
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        spacing: 10

                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                        Text { text: "ИЛИ РУЧНОЙ ВВОД"; font.pixelSize: 10; font.bold: true; color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66" }
                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                    }

                    Text {
                        text: "Токен сессии (oauth_token):"
                        font.pixelSize: 12
                        font.bold: true
                        color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                    }

                    ArgonInputField {
                        id: scTokenField
                        leftIconName: "key"
                        placeholderText: "2-293... или oauth_token"
                        onAccepted: {
                            if (text.trim().length > 0) player.saveToken("SoundCloud", text.trim())
                        }
                    }

                    ArgonActionButton {
                        text: "Сохранить токен SoundCloud"
                        isSecondary: true
                        btnColor: "#FF5500"
                        enabled: scTokenField.text.trim().length > 0
                        onClicked: player.saveToken("SoundCloud", scTokenField.text.trim())
                    }
                }

                // =============================================================
                // 4. ФОРМА ВХОДА YOUTUBE MUSIC
                // =============================================================
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: authPopup.effectiveService === "YouTube"

                    // Service Name on one line
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: "YouTube Music"
                            font.pixelSize: 15
                            font.bold: true
                            color: "#FFFFFF"
                        }

                        Text {
                            text: "Вход через аккаунт Google или ввод сессионных кук"
                            font.pixelSize: 12
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }
                    }

                    // Action button on the subsequent row
                    ArgonActionButton {
                        text: "Войти через Google (WebView)"
                        iconName: "globe"
                        btnColor: "#FF3333"
                        textColor: "#FFFFFF"
                        onClicked: {
                            authPopup.close()
                            player.startWebViewAuth("YouTube")
                        }
                    }

                    Text {
                        text: "Откроется страница авторизации Google. Сессионные куки YouTube Music (SAPISID) будут перехвачены автоматически."
                        font.pixelSize: 11
                        color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }

                    // Divider with "ИЛИ"
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        spacing: 10

                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                        Text { text: "ИЛИ РУЧНОЙ ВВОД"; font.pixelSize: 10; font.bold: true; color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66" }
                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                    }

                    Text {
                        text: "Сессионные куки (SID=...; SAPISID=...):"
                        font.pixelSize: 12
                        font.bold: true
                        color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                    }

                    ArgonInputField {
                        id: ytCookieField
                        leftIconName: "key"
                        placeholderText: "Вставьте куки сессии Google / YouTube"
                        onAccepted: {
                            if (text.trim().length > 0) player.saveToken("YouTube", text.trim())
                        }
                    }

                    ArgonActionButton {
                        text: "Сохранить куки YouTube"
                        isSecondary: true
                        btnColor: "#FF3333"
                        enabled: ytCookieField.text.trim().length > 0
                        onClicked: player.saveToken("YouTube", ytCookieField.text.trim())
                    }
                }

                // =============================================================
                // 5. ФОРМА ВХОДА SPOTIFY
                // =============================================================
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: authPopup.effectiveService === "Spotify"

                    // Service Name on one line
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: "Spotify"
                            font.pixelSize: 15
                            font.bold: true
                            color: "#FFFFFF"
                        }

                        Text {
                            text: "Авторизация PKCE или ввод сессионного SP_DC токена"
                            font.pixelSize: 12
                            color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                        }
                    }

                    // Disclaimer & Caution Box for Spotify
                    Rectangle {
                        Layout.fillWidth: true
                        radius: 12
                        color: "#261909"
                        border.color: "#D97706"
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ArgonIcon {
                                    name: "alert-triangle"
                                    size: 16
                                    color: "#F59E0B"
                                }

                                Text {
                                    text: "Внимание: Сторонний клиент Spotify"
                                    font.bold: true
                                    font.pixelSize: 13
                                    color: "#F59E0B"
                                    Layout.fillWidth: true
                                }
                            }

                            Text {
                                text: "Spotify может временно ограничивать доступ сторонним приложениям или запрашивать сброс пароля. Рекомендуется использовать неосновной аккаунт."
                                font.pixelSize: 11
                                color: "#FDE68A"
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }

                            // Interactive confirmation box
                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 8
                                color: authPopup.spotifyDisclaimerAccepted ? "#14301D" : "#1B140B"
                                border.color: authPopup.spotifyDisclaimerAccepted ? "#1DB954" : "#78350F"
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Rectangle {
                                        width: 18
                                        height: 18
                                        radius: 4
                                        color: authPopup.spotifyDisclaimerAccepted ? "#1DB954" : "transparent"
                                        border.color: authPopup.spotifyDisclaimerAccepted ? "#1DB954" : "#9CA3AF"
                                        border.width: 1.5

                                        ArgonIcon {
                                            visible: authPopup.spotifyDisclaimerAccepted
                                            anchors.centerIn: parent
                                            name: "check"
                                            size: 12
                                            color: "#FFFFFF"
                                        }
                                    }

                                    Text {
                                        text: "Я понимаю риски и принимаю условия"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: authPopup.spotifyDisclaimerAccepted ? "#4ADE80" : "#D1D5DB"
                                        Layout.fillWidth: true
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: authPopup.spotifyDisclaimerAccepted = !authPopup.spotifyDisclaimerAccepted
                                }
                            }
                        }
                    }

                    // Action button on the subsequent row
                    ArgonActionButton {
                        text: "Войти через Spotify (WebView)"
                        iconName: "globe"
                        btnColor: "#1DB954"
                        textColor: "#FFFFFF"
                        enabled: authPopup.spotifyDisclaimerAccepted
                        onClicked: {
                            authPopup.close()
                            player.startWebViewAuth("Spotify")
                        }
                    }

                    Text {
                        text: "Вход с авторизацией по протоколу PKCE. Токен сохранится автоматически."
                        font.pixelSize: 11
                        color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }

                    // Divider with "ИЛИ"
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        spacing: 10

                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                        Text { text: "ИЛИ РУЧНОЙ ВВОД"; font.pixelSize: 10; font.bold: true; color: (typeof window !== "undefined" && window.colTextSubdued) ? window.colTextSubdued : "#5C5C66" }
                        Rectangle { Layout.fillWidth: true; height: 1; color: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#242432" }
                    }

                    Text {
                        text: "SP_DC cookie или токен сессии вручную:"
                        font.pixelSize: 12
                        font.bold: true
                        color: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9E9EA8"
                    }

                    ArgonInputField {
                        id: spTokenField
                        leftIconName: "key"
                        placeholderText: "AQD... или токен сессии"
                        enabled: authPopup.spotifyDisclaimerAccepted
                        onAccepted: {
                            if (text.trim().length > 0 && authPopup.spotifyDisclaimerAccepted) {
                                player.saveToken("Spotify", text.trim())
                            }
                        }
                    }

                    ArgonActionButton {
                        text: "Сохранить токен Spotify"
                        isSecondary: true
                        btnColor: "#1DB954"
                        enabled: authPopup.spotifyDisclaimerAccepted && spTokenField.text.trim().length > 0
                        onClicked: player.saveToken("Spotify", spTokenField.text.trim())
                    }
                }

                // Нижний отступ для комфортной прокрутки на мобильных устройствах
                Item {
                    Layout.fillWidth: true
                    height: 16
                }
            }
        }
    }
}
