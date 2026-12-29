import QtQuick
import Quickshell
import "../theme"

// 顶栏统一琉璃半透明悬浮提示框（对齐 waybar tooltip 样式）
PopupWindow {
    id: root

    required property var parentBar
    property var targetItem: null
    property string text: ""
    property bool showing: false

    visible: showing && text.length > 0 && targetItem !== null
    color: "transparent"

    implicitWidth: Math.min(440, tooltipLabel.implicitWidth + 24)
    implicitHeight: tooltipLabel.implicitHeight + 16

    anchor.window: parentBar
    anchor.item: targetItem
    anchor.edges: Edges.Bottom
    anchor.gravity: Edges.Bottom
    anchor.margins.top: 6

    Rectangle {
        anchors.fill: parent
        radius: 10
        border.width: 1
        border.color: Theme.tooltipBorder

        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Theme.panelBgStart }
            GradientStop { position: 0.5; color: Theme.panelBgMid }
            GradientStop { position: 1.0; color: Theme.panelBgEnd }
        }

        // 顶部柔和内高光
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            anchors.topMargin: 1
            height: 1
            color: Theme.barHighlight
        }

        Text {
            id: tooltipLabel
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            text: root.text
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.tooltipFontSize
            wrapMode: Text.Wrap
            lineHeight: 1.25
        }
    }
}
