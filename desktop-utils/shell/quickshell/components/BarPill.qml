import QtQuick
import "../theme"

// 顶栏模块通用交互容器：悬停背景、点击、滚轮、统一 Tooltip 驱动
Rectangle {
    id: root

    property var barWindow: null
    property string tooltipText: ""
    property bool cardStyle: false
    property bool activeHighlight: false
    property bool interactive: true
    property int horizontalPadding: 10
    property int verticalInset: cardStyle ? 4 : 2

    default property alias content: contentHolder.data

    signal clicked(var mouse)
    signal rightClicked(var mouse)
    signal middleClicked(var mouse)
    signal wheelUp()
    signal wheelDown()

    readonly property bool hovered: hoverArea.containsMouse

    implicitWidth: contentHolder.implicitWidth + horizontalPadding * 2
    implicitHeight: Math.max(24, Theme.barHeight - verticalInset * 2)
    radius: Theme.moduleRadius

    color: {
        if (activeHighlight)
            return Theme.menuSelectedBg;
        if (interactive && hoverArea.containsMouse)
            return Theme.hoverBg;
        if (cardStyle)
            return Theme.panelCardBg;
        return "transparent";
    }

    border.width: (cardStyle || activeHighlight) ? 1 : 0
    border.color: activeHighlight ? Theme.menuSelectedBorder : Theme.panelCardBorder

    Behavior on color {
        ColorAnimation { duration: 180 }
    }
    Behavior on border.color {
        ColorAnimation { duration: 180 }
    }

    Item {
        id: contentHolder
        anchors.centerIn: parent
        implicitWidth: childrenRect.width
        implicitHeight: childrenRect.height
        width: implicitWidth
        height: implicitHeight
    }

    onTooltipTextChanged: {
        if (hoverArea.containsMouse && barWindow)
            barWindow.updateTooltipText(root, tooltipText);
    }

    MouseArea {
        id: hoverArea
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        cursorShape: root.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor

        onEntered: {
            if (root.barWindow && root.tooltipText.length > 0)
                root.barWindow.showTooltip(root, root.tooltipText);
        }
        onExited: {
            if (root.barWindow)
                root.barWindow.hideTooltip(root);
        }
        onClicked: mouse => {
            if (mouse.button === Qt.LeftButton)
                root.clicked(mouse);
            else if (mouse.button === Qt.RightButton)
                root.rightClicked(mouse);
            else if (mouse.button === Qt.MiddleButton)
                root.middleClicked(mouse);
        }
        onWheel: wheel => {
            if (wheel.angleDelta.y > 0)
                root.wheelUp();
            else if (wheel.angleDelta.y < 0)
                root.wheelDown();
        }
    }
}
