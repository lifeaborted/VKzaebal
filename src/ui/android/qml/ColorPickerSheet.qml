import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    anchors.fill: parent
    visible: opacity > 0
    opacity: 0
    z: 300

    property string targetTitle: "Выбор цвета"
    property color initialColor: "#47B881"
    property color currentColor: "#47B881"
    property color defaultColor: "#47B881"

    property real currentH: 0.4
    property real currentS: 0.6
    property real currentV: 0.7

    signal colorAccepted(string hexColor)
    signal closed()

    function wcagContrastText(c) {
        var col = Qt.color(c)
        var lin = function(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
        var lum = 0.2126 * lin(col.r) + 0.7152 * lin(col.g) + 0.0722 * lin(col.b)
        return lum > 0.1855 ? "#09090C" : "#FFFFFF"
    }

    function open(title, initialHex, defaultHex) {
        targetTitle = title
        initialColor = Qt.color(initialHex || "#47B881")
        defaultColor = Qt.color(defaultHex || "#47B881")
        currentColor = initialColor

        // Calculate HSV
        syncHsvFromColor(currentColor)
        opacity = 1
    }

    function close() {
        opacity = 0
        root.closed()
    }

    function syncHsvFromColor(c) {
        var r = c.r, g = c.g, b = c.b
        var max = Math.max(r, g, b), min = Math.min(r, g, b)
        var d = max - min
        var h = 0
        var s = (max === 0 ? 0 : d / max)
        var v = max

        if (max !== min) {
            if (max === r) h = (g - b) / d + (g < b ? 6 : 0)
            else if (max === g) h = (b - r) / d + 2
            else if (max === b) h = (r - g) / d + 4
            h /= 6
        }
        currentH = h
        currentS = s
        currentV = v
    }

    function colorToHex(c) {
        var r = Math.round(c.r * 255).toString(16).padStart(2, '0')
        var g = Math.round(c.g * 255).toString(16).padStart(2, '0')
        var b = Math.round(c.b * 255).toString(16).padStart(2, '0')
        return "#" + (r + g + b).toUpperCase()
    }

    function updateFromHsv() {
        currentColor = Qt.hsva(currentH, currentS, currentV, 1.0)
    }

    Behavior on opacity {
        NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
    }

    // Backdrop
    Rectangle {
        anchors.fill: parent
        color: "#99000000"

        MouseArea {
            anchors.fill: parent
            onClicked: root.close()
        }
    }

    // Modal Content
    Rectangle {
        id: sheetBox
        width: Math.min((parent ? parent.width : 400) - 24, 380)
        implicitHeight: pickerCol.implicitHeight + 36
        height: implicitHeight
        anchors.centerIn: parent
        radius: 14
        color: "#15171E"
        border.color: "#24FFFFFF"
        border.width: 1

        MouseArea {
            anchors.fill: parent // Consume clicks
        }

        ColumnLayout {
            id: pickerCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 14

            // Header
            RowLayout {
                Layout.fillWidth: true

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: root.targetTitle
                        font.pixelSize: 16
                        font.bold: true
                        color: "#FFFFFF"
                    }

                    Text {
                        text: "Настройте тон, насыщенность и яркость"
                        font.pixelSize: 11
                        color: "#9E9EA8"
                    }
                }

                Rectangle {
                    width: 32
                    height: 32
                    radius: 16
                    color: "#22222E"

                    ArgonIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 14
                        color: "#FFFFFF"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.close()
                    }
                }
            }

            // Preview & Hex Input Box
            Rectangle {
                Layout.fillWidth: true
                height: 54
                radius: 10
                color: "#0B0C10"
                border.color: "#18FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 12

                    // Color Swatch
                    Rectangle {
                        width: 50
                        height: 38
                        radius: 8
                        color: root.currentColor
                        border.color: "#33FFFFFF"
                        border.width: 1
                    }

                    // Hex Text Input
                    TextInput {
                        id: hexInput
                        Layout.fillWidth: true
                        text: root.colorToHex(root.currentColor)
                        font.pixelSize: 16
                        font.family: "JetBrains Mono, monospace"
                        font.bold: true
                        color: "#FFFFFF"
                        verticalAlignment: TextInput.AlignVCenter
                        maximumLength: 7

                        onEditingFinished: {
                            var t = text.trim()
                            if (/^#[0-9A-Fa-f]{6}$/.test(t)) {
                                root.currentColor = Qt.color(t)
                                root.syncHsvFromColor(root.currentColor)
                            } else {
                                text = root.colorToHex(root.currentColor)
                            }
                        }
                    }

                    // Reset button
                    Rectangle {
                        width: 74
                        height: 32
                        radius: 6
                        color: "#22222E"

                        Text {
                            anchors.centerIn: parent
                            text: "Сброс"
                            font.pixelSize: 11
                            font.bold: true
                            color: "#9E9EA8"
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.currentColor = root.defaultColor
                                root.syncHsvFromColor(root.currentColor)
                            }
                        }
                    }
                }
            }

            // 1. Оттенок (Hue Slider)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "Оттенок (Hue)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#9E9EA8"
                        Layout.fillWidth: true
                    }
                    Text {
                        text: Math.round(root.currentH * 360) + "°"
                        font.pixelSize: 11
                        font.family: "JetBrains Mono"
                        color: "#9E9EA8"
                    }
                }

                // Hue Gradient Track (48px touch target)
                Item {
                    Layout.fillWidth: true
                    height: 48

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        height: 18
                        radius: 9
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.00; color: "#FF0000" }
                            GradientStop { position: 0.17; color: "#FFFF00" }
                            GradientStop { position: 0.33; color: "#00FF00" }
                            GradientStop { position: 0.50; color: "#00FFFF" }
                            GradientStop { position: 0.67; color: "#0000FF" }
                            GradientStop { position: 0.83; color: "#FF00FF" }
                            GradientStop { position: 1.00; color: "#FF0000" }
                        }

                        // Thumb
                        Rectangle {
                            x: Math.max(0, Math.min(parent.width - width, root.currentH * parent.width - width / 2))
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22
                            height: 22
                            radius: 11
                            color: Qt.hsva(root.currentH, 1.0, 1.0, 1.0)
                            border.color: "#FFFFFF"
                            border.width: 2
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        function setH(mouseX) {
                            root.currentH = Math.max(0.0, Math.min(1.0, mouseX / width))
                            root.updateFromHsv()
                        }
                        onPressed: setH(mouse.x)
                        onPositionChanged: if (pressed) setH(mouse.x)
                    }
                }
            }

            // 2. Насыщенность (Saturation Slider)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "Насыщенность (Saturation)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#9E9EA8"
                        Layout.fillWidth: true
                    }
                    Text {
                        text: Math.round(root.currentS * 100) + "%"
                        font.pixelSize: 11
                        font.family: "JetBrains Mono"
                        color: "#9E9EA8"
                    }
                }

                Item {
                    Layout.fillWidth: true
                    height: 48

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        height: 18
                        radius: 9
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: Qt.hsva(root.currentH, 0.0, root.currentV, 1.0) }
                            GradientStop { position: 1.0; color: Qt.hsva(root.currentH, 1.0, root.currentV, 1.0) }
                        }

                        Rectangle {
                            x: Math.max(0, Math.min(parent.width - width, root.currentS * parent.width - width / 2))
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22
                            height: 22
                            radius: 11
                            color: root.currentColor
                            border.color: "#FFFFFF"
                            border.width: 2
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        function setS(mouseX) {
                            root.currentS = Math.max(0.0, Math.min(1.0, mouseX / width))
                            root.updateFromHsv()
                        }
                        onPressed: setS(mouse.x)
                        onPositionChanged: if (pressed) setS(mouse.x)
                    }
                }
            }

            // 3. Яркость (Lightness/Value Slider)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: "Яркость (Brightness)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#9E9EA8"
                        Layout.fillWidth: true
                    }
                    Text {
                        text: Math.round(root.currentV * 100) + "%"
                        font.pixelSize: 11
                        font.family: "JetBrains Mono"
                        color: "#9E9EA8"
                    }
                }

                Item {
                    Layout.fillWidth: true
                    height: 48

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        height: 18
                        radius: 9
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: "#000000" }
                            GradientStop { position: 1.0; color: Qt.hsva(root.currentH, root.currentS, 1.0, 1.0) }
                        }

                        Rectangle {
                            x: Math.max(0, Math.min(parent.width - width, root.currentV * parent.width - width / 2))
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22
                            height: 22
                            radius: 11
                            color: root.currentColor
                            border.color: "#FFFFFF"
                            border.width: 2
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        function setV(mouseX) {
                            root.currentV = Math.max(0.0, Math.min(1.0, mouseX / width))
                            root.updateFromHsv()
                        }
                        onPressed: setV(mouse.x)
                        onPositionChanged: if (pressed) setV(mouse.x)
                    }
                }
            }

            Item { height: 4 }

            // Action Buttons (Apply / Cancel)
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    height: 42
                    radius: 8
                    color: "#22222E"

                    Text {
                        anchors.centerIn: parent
                        text: "Отмена"
                        font.pixelSize: 13
                        font.bold: true
                        color: "#9E9EA8"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.close()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 42
                    radius: 8
                    color: root.currentColor

                    Text {
                        anchors.centerIn: parent
                        text: "Применить"
                        font.pixelSize: 13
                        font.bold: true
                        // Dynamic WCAG 2.2 relative luminance contrast text color
                        color: root.wcagContrastText(root.currentColor)
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            var hex = root.colorToHex(root.currentColor)
                            root.colorAccepted(hex)
                            root.close()
                        }
                    }
                }
            }
        }
    }
}
