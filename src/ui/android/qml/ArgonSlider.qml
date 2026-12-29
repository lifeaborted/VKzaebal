import QtQuick
import QtQuick.Controls

Slider {
    id: root
    property color accentColor: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color textPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"

    implicitHeight: 40

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + root.availableHeight / 2 - 2
        width: root.availableWidth
        height: 4
        radius: 2
        color: "#26FFFFFF"

        Rectangle {
            anchors.fill: parent
            radius: 2
            color: root.accentColor

            transform: Scale {
                origin.x: 0
                xScale: Math.max(0.0, Math.min(1.0, root.visualPosition))
            }
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: 18
        height: 18
        radius: 9
        color: root.textPrimary
        border.color: root.accentColor
        border.width: 2.5
        scale: root.pressed ? 1.18 : 1.0

        Behavior on scale {
            NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
        }
    }
}
