import QtQuick
import QtQuick.Window

Item {
    id: root
    property string sourceName: "VK"
    property real badgeSize: 14

    width: badgeSize
    height: badgeSize

    readonly property string iconPath: {
        var s = (sourceName || "").toUpperCase()
        if (s.indexOf("VK") !== -1) return "qrc:/ui/android/assets/icons/services/vk.svg"
        if (s.indexOf("SOUNDCLOUD") !== -1 || s === "SC") return "qrc:/ui/android/assets/icons/services/soundcloud.svg"
        if (s.indexOf("YANDEX") !== -1 || s === "YA") return "qrc:/ui/android/assets/icons/services/yandex.svg"
        if (s.indexOf("YOUTUBE") !== -1 || s === "YT") return "qrc:/ui/android/assets/icons/services/youtube.svg"
        if (s.indexOf("OFFLINE") !== -1 || s === "DL" || s === "СКАЧАННЫЕ") return "qrc:/ui/android/assets/icons/services/offline.svg"
        if (s.indexOf("SPOTIFY") !== -1 || s === "SP") return ""
        return "qrc:/ui/android/assets/icons/services/all.svg"
    }

    Image {
        id: iconImg
        anchors.fill: parent
        source: root.iconPath
        readonly property int rasterPx: Math.max(32, Math.round(root.badgeSize * Math.max(2.0, Screen.devicePixelRatio)))
        sourceSize: Qt.size(rasterPx, rasterPx)
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: false
        asynchronous: false
        visible: root.iconPath !== "" && status === Image.Ready
    }

    // Текстовый фоллбэк (Spotify или если SVG не загрузился)
    Rectangle {
        anchors.fill: parent
        visible: !iconImg.visible
        radius: Math.max(3, Math.round(root.badgeSize * 0.22))
        color: {
            var s = (root.sourceName || "").toUpperCase()
            if (s.indexOf("VK") !== -1) return "#0077FF"
            if (s.indexOf("SOUNDCLOUD") !== -1 || s === "SC") return "#FF5500"
            if (s.indexOf("YANDEX") !== -1 || s === "YA") return "#181820"
            if (s.indexOf("YOUTUBE") !== -1 || s === "YT") return "#FF0033"
            if (s.indexOf("SPOTIFY") !== -1 || s === "SP") return "#1DB954"
            if (s.indexOf("OFFLINE") !== -1 || s === "DL" || s === "СКАЧАННЫЕ") return "#2A7E56"
            return "#5C5C66"
        }

        Text {
            anchors.centerIn: parent
            text: {
                var s = (root.sourceName || "").toUpperCase()
                if (s.indexOf("VK") !== -1) return "VK"
                if (s.indexOf("SOUNDCLOUD") !== -1 || s === "SC") return "SC"
                if (s.indexOf("YANDEX") !== -1 || s === "YA") return "YA"
                if (s.indexOf("YOUTUBE") !== -1 || s === "YT") return "YT"
                if (s.indexOf("SPOTIFY") !== -1 || s === "SP") return "SP"
                if (s.indexOf("OFFLINE") !== -1 || s === "DL" || s === "СКАЧАННЫЕ") return "DL"
                return "ALL"
            }
            color: "#FFFFFF"
            font.pixelSize: Math.max(7, Math.round(root.badgeSize * 0.6))
            font.bold: true
        }
    }
}
