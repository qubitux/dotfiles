import QtQuick
import Quickshell
import Quickshell.Hyprland
import "../theme"

// 顶栏下拉琉璃弹窗基类：支持锚定定位、点击外部自动关闭（HyprlandFocusGrab）
PopupWindow {
    id: root

    required property var parentBar
    property var targetItem: null
    property int popupPadding: 8
    property int edgeMarginTop: 6
    default property alias content: container.data

    signal dismissed()

    color: "transparent"

    anchor.window: parentBar
    anchor.item: targetItem
    anchor.edges: Edges.Bottom
    anchor.gravity: Edges.Bottom
    anchor.margins.top: edgeMarginTop

    implicitWidth: container.implicitWidth + popupPadding * 2
    implicitHeight: container.implicitHeight + popupPadding * 2

    HyprlandFocusGrab {
        active: root.visible && Hyprland.focusedMonitor !== null
        windows: [root, root.parentBar]
        onCleared: {
            if (root.visible) {
                root.visible = false;
                root.dismissed();
            }
        }
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: 12
        border.width: 1
        border.color: Theme.menuBorder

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
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: 1
            height: 1
            color: Theme.barHighlight
        }

        Item {
            id: container
            anchors.fill: parent
            anchors.margins: root.popupPadding
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
        }
    }
}
