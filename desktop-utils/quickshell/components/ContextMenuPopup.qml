pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import "../theme"

// 通用琉璃下拉菜单（对齐 waybar power_menu / clock_menu / bar_menu 风格）
GlassPopup {
    id: root

    // items: [{ label, action, separator?, enabled?, accentColor? }]
    property var menuItems: []
    property int minMenuWidth: 210

    popupPadding: 6

    ColumnLayout {
        id: menuCol
        width: Math.max(root.minMenuWidth, implicitWidth)
        spacing: 2

        Repeater {
            model: root.menuItems

            delegate: Item {
                id: rowWrapper
                required property var modelData

                readonly property bool isSep: Boolean(modelData.separator)
                readonly property bool isEnabled: modelData.enabled === undefined ? true : Boolean(modelData.enabled)

                Layout.fillWidth: true
                implicitWidth: isSep ? root.minMenuWidth : (entryLabel.implicitWidth + 28)
                implicitHeight: isSep ? 9 : 32

                // 分隔线
                Rectangle {
                    visible: rowWrapper.isSep
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    height: 1
                    color: Theme.menuBorder
                }

                // 菜单项
                Rectangle {
                    visible: !rowWrapper.isSep
                    anchors.fill: parent
                    radius: 8
                    color: (rowWrapper.isEnabled && itemMouse.containsMouse)
                        ? Theme.menuSelectedBg
                        : "transparent"
                    border.width: (rowWrapper.isEnabled && itemMouse.containsMouse) ? 1 : 0
                    border.color: Theme.menuSelectedBorder

                    Behavior on color {
                        ColorAnimation { duration: 120 }
                    }

                    Text {
                        id: entryLabel
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        text: rowWrapper.modelData.label || ""
                        color: {
                            if (!rowWrapper.isEnabled)
                                return Theme.accentGreen;
                            if (itemMouse.containsMouse)
                                return Theme.menuSelectedText;
                            if (rowWrapper.modelData.accentColor)
                                return rowWrapper.modelData.accentColor;
                            return Theme.menuText;
                        }
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSize
                        font.bold: !rowWrapper.isEnabled
                        elide: Text.ElideRight
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: rowWrapper.isEnabled
                        cursorShape: rowWrapper.isEnabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                        onClicked: {
                            root.visible = false;
                            root.dismissed();
                            if (typeof rowWrapper.modelData.action === "function")
                                rowWrapper.modelData.action();
                        }
                    }
                }
            }
        }
    }
}
