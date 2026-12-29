import QtQuick

Item {
    id: root
    property bool checked: false
    property color accentColor: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"

    signal toggled(bool checked)

    implicitWidth: 52
    implicitHeight: 48

    function thumbColorOnAccent() {
        if (typeof window !== "undefined" && window.contrastOn) {
            return window.contrastOn(root.accentColor)
        }
        var col = Qt.color(root.accentColor)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        return (0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)) > 0.1855 ? "#0B0C10" : "#F5F6F8"
    }

    Rectangle {
        id: track
        anchors.centerIn: parent
        width: 48
        height: 28
        radius: 14
        color: root.checked ? root.accentColor : "#26FFFFFF"
        border.color: root.checked ? root.accentColor : "#2EFFFFFF"
        border.width: 1
        scale: switchMa.pressed ? 0.94 : 1.0

        Behavior on scale {
            NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: thumb
            width: 22
            height: 22
            radius: 11
            y: 3
            x: 3
            color: root.checked ? root.thumbColorOnAccent() : "#E4E6EC"
            scale: switchMa.pressed ? 0.92 : 1.0

            transform: Translate {
                id: thumbSlide
                x: root.checked ? 20 : 0
                Behavior on x {
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }
            }

            Behavior on scale {
                NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
            }
        }
    }

    MouseArea {
        id: switchMa
        anchors.fill: parent
        onClicked: {
            if (typeof player !== "undefined" && player) {
                player.triggerHaptic()
            }
            root.toggled(!root.checked)
        }
    }
}
