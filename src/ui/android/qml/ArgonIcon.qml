import QtQuick
import QtQuick.Window
import QtQuick.Controls.impl

Item {
    id: root
    property string name: "home"
    property real size: 22
    property color color: "#FFFFFF"
    property real strokeWidth: 1.8

    width: size
    height: size

    readonly property string resolvedName: {
        var n = (name || "home").toLowerCase()
        if (n === "shazam") return "radar"
        if (n === "dots") return "more"
        if (n === "lyrics") return "music"
        if (n === "x") return "close"
        if (n === "back") return "arrow-left"
        if (n === "gear") return "settings"
        if (n === "list") return "queue"
        return n
    }

    readonly property url svgSource: "qrc:/ui/android/assets/icons/ui/" + resolvedName + ".svg"

    IconImage {
        anchors.fill: parent
        source: root.svgSource
        color: root.color
        readonly property int rasterPx: Math.max(32, Math.round(root.size * Math.max(2.0, Screen.devicePixelRatio)))
        sourceSize: Qt.size(rasterPx, rasterPx)
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: false
    }
}
