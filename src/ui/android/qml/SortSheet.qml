import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    x: 0
    y: parent ? (parent.height - height) : 0
    width: parent ? parent.width : 360
    height: Math.min(340, parent ? parent.height * 0.55 : 340)
    padding: 0
    z: 1000
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    signal sortSelected(string mode, string label)

    readonly property color colBgSurface: (typeof window !== "undefined" && window.colBgSurfaceElevated) ? window.colBgSurfaceElevated : "#15171E"
    readonly property color colBgHighlight: (typeof window !== "undefined" && window.colBgHighlight) ? window.colBgHighlight : "#222530"
    readonly property color colBorderShell: (typeof window !== "undefined" && window.colBorderShell) ? window.colBorderShell : "#18FFFFFF"
    readonly property color colBorderInner: (typeof window !== "undefined" && window.colBorderInner) ? window.colBorderInner : "#0FFFFFFF"
    readonly property color colAccentGreen: (typeof window !== "undefined" && window.colAccentActive) ? window.colAccentActive : "#47B881"
    readonly property color colTextPrimary: (typeof window !== "undefined" && window.colTextPrimary) ? window.colTextPrimary : "#F5F6F8"
    readonly property color colTextSecondary: (typeof window !== "undefined" && window.colTextSecondary) ? window.colTextSecondary : "#9EA4B0"

    background: Rectangle {
        color: root.colBgSurface
        radius: 20
        border.color: root.colBorderShell
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 200; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 200; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 180; easing.type: Easing.InCubic }
            NumberAnimation { property: "scale"; from: 1.0; to: 0.96; duration: 180; easing.type: Easing.InCubic }
        }
    }

    contentItem: ColumnLayout {
        id: sortCol
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 16
        anchors.bottomMargin: 24
        spacing: 6

        // Handle
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 36
            height: 4
            radius: 2
            color: "#26FFFFFF"
            Layout.bottomMargin: 4
        }

        Text {
            text: "Сортировка треков"
            font.pixelSize: 15
            font.bold: true
            color: root.colTextPrimary
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.bottomMargin: 6
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.colBorderInner
            Layout.bottomMargin: 4
        }

        Repeater {
            model: [
                { mode: "date-desc", label: "По дате добавления (новые)" },
                { mode: "date-asc", label: "По дате добавления (старые)" },
                { mode: "title-asc", label: "По названию (А → Я)" },
                { mode: "artist-asc", label: "По исполнителю (А → Я)" }
            ]

            delegate: Rectangle {
                Layout.fillWidth: true
                height: 44
                radius: 10
                color: optMouse.pressed ? root.colBgHighlight : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12

                    ArgonIcon {
                        name: "sort"
                        size: 16
                        color: root.colTextSecondary
                    }

                    Text {
                        text: modelData.label
                        font.pixelSize: 13
                        font.bold: true
                        color: root.colTextPrimary
                        Layout.fillWidth: true
                    }
                }

                MouseArea {
                    id: optMouse
                    anchors.fill: parent
                    onClicked: {
                        root.sortSelected(modelData.mode, modelData.label)
                        root.close()
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.colBorderInner
            Layout.topMargin: 4
            Layout.bottomMargin: 4
        }

        Rectangle {
            Layout.fillWidth: true
            height: 42
            radius: 10
            color: "#0DFFFFFF"

            Text {
                anchors.centerIn: parent
                text: "Отмена"
                font.pixelSize: 13
                font.bold: true
                color: root.colTextSecondary
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.close()
            }
        }
    }
}
