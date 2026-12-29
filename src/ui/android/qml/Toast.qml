import QtQuick
import QtQuick.Layouts

Item {
    id: root
    anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
    width: pillRect.width
    height: pillRect.height
    z: 5000

    property string message: ""
    property bool isShown: false

    readonly property color colGlass: (typeof window !== "undefined" && window.colGlassStrong) ? window.colGlassStrong : "#F0181A22"
    readonly property color colBorder: (typeof window !== "undefined" && window.colBorderGlass) ? window.colBorderGlass : "#24FFFFFF"
    readonly property color colAccent: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colText: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"

    function show(text) {
        message = text
        isShown = true
        dismissTimer.restart()
    }

    Timer {
        id: dismissTimer
        interval: 2400
        onTriggered: root.isShown = false
    }

    Rectangle {
        id: pillRect
        anchors.centerIn: parent
        height: 38
        width: Math.min(toastRow.implicitWidth + 32, root.parent ? root.parent.width - 40 : 320)
        radius: 19
        color: root.colGlass
        border.color: root.colBorder
        border.width: 1
        opacity: root.isShown ? 1.0 : 0.0
        scale: root.isShown ? 1.0 : 0.92

        Behavior on opacity {
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        Behavior on scale {
            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
        }

        RowLayout {
            id: toastRow
            anchors.centerIn: parent
            spacing: 8

            ArgonIcon {
                name: "check"
                size: 13
                color: root.colAccent
            }

            Text {
                text: root.message
                font.pixelSize: 12
                font.weight: Font.Medium
                color: root.colText
                elide: Text.ElideRight
            }
        }
    }
}
