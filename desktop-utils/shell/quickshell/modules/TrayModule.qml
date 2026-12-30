pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Services.SystemTray
import Quickshell.Widgets
import "../theme"

// 系统托盘模块（支持 SNI 图标、Passive/NeedsAttention 状态与原生 DBusMenu 右键菜单）
Rectangle {
    id: root

    required property var barWindow

    readonly property var trayItems: SystemTray.items.values || []

    visible: trayItems.length > 0
    implicitWidth: trayRow.implicitWidth + 16
    implicitHeight: Theme.barHeight - 4
    radius: Theme.moduleRadius
    color: trayHover.hovered ? Theme.hoverBg : "transparent"

    Behavior on color { ColorAnimation { duration: 180 } }

    HoverHandler {
        id: trayHover
    }

    RowLayout {
        id: trayRow
        anchors.centerIn: parent
        spacing: 8

        Repeater {
            model: root.trayItems

            delegate: Rectangle {
                id: itemBox
                required property var modelData

                readonly property bool isPassive: modelData && modelData.status === Status.Passive
                readonly property bool needsAttention: modelData && modelData.status === Status.NeedsAttention

                implicitWidth: 22
                implicitHeight: 22
                radius: 6
                color: needsAttention
                    ? Theme.hoverBg
                    : (itemMouse.containsMouse ? Theme.hoverBg : "transparent")
                opacity: isPassive && !itemMouse.containsMouse ? 0.55 : 1.0

                Behavior on opacity { NumberAnimation { duration: 150 } }

                IconImage {
                    anchors.centerIn: parent
                    source: itemBox.modelData ? (itemBox.modelData.icon || "") : ""
                    implicitSize: 16
                }

                QsMenuAnchor {
                    id: menuAnchor
                    menu: itemBox.modelData ? itemBox.modelData.menu : null
                    anchor.window: root.barWindow
                    anchor.item: itemBox
                    anchor.edges: Edges.Bottom
                    anchor.gravity: Edges.Bottom
                    anchor.margins.top: 6
                }

                MouseArea {
                    id: itemMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                    cursorShape: Qt.PointingHandCursor

                    onEntered: {
                        if (root.barWindow && itemBox.modelData) {
                            const title = itemBox.modelData.tooltipTitle || itemBox.modelData.title || itemBox.modelData.id || "";
                            const desc = itemBox.modelData.tooltipDescription || "";
                            const tip = desc.length > 0 && desc !== title ? (title + "\n" + desc) : title;
                            if (tip.length > 0)
                                root.barWindow.showTooltip(itemBox, tip);
                        }
                    }
                    onExited: {
                        if (root.barWindow)
                            root.barWindow.hideTooltip(itemBox);
                    }
                    onClicked: mouse => {
                        const it = itemBox.modelData;
                        if (!it)
                            return;
                        if (root.barWindow)
                            root.barWindow.closePopups();

                        if (mouse.button === Qt.RightButton) {
                            if (it.hasMenu && it.menu)
                                menuAnchor.open();
                            else
                                it.secondaryActivate();
                        } else if (mouse.button === Qt.MiddleButton) {
                            it.secondaryActivate();
                        } else if (mouse.button === Qt.LeftButton) {
                            if (it.onlyMenu && it.hasMenu && it.menu)
                                menuAnchor.open();
                            else
                                it.activate();
                        }
                    }
                    onWheel: wheel => {
                        if (itemBox.modelData)
                            itemBox.modelData.scroll(wheel.angleDelta.y, false);
                    }
                }
            }
        }
    }
}
