pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Widgets
import "../theme"

// Hyprland 工作区与窗口任务栏图标（对齐 waybar #workspaces 与 workspace-taskbar 风格）
Rectangle {
    id: root

    required property var barWindow
    required property var screen

    readonly property var hyprMonitor: screen ? Hyprland.monitorFor(screen) : null

    // 过滤常规工作区（id > 0），优先显示当前屏幕所属工作区并按 id 升序排列
    readonly property var workspaceList: {
        const all = Hyprland.workspaces.values || [];
        const mon = root.hyprMonitor;
        let filtered = [];
        for (let i = 0; i < all.length; i++) {
            const ws = all[i];
            if (!ws || ws.id <= 0)
                continue;
            if (!mon || !ws.monitor || ws.monitor.id === mon.id)
                filtered.push(ws);
        }
        filtered.sort((a, b) => a.id - b.id);
        return filtered;
    }

    visible: workspaceList.length > 0
    implicitWidth: wsRow.implicitWidth + 8
    implicitHeight: Theme.barHeight - 6
    radius: Theme.cardRadius
    color: Theme.panelCardBg
    border.width: 1
    border.color: Theme.panelCardBorder

    function resolveIcon(toplevel) {
        if (!toplevel)
            return "";
        const waylandAppId = toplevel.wayland ? (toplevel.wayland.appId || "") : "";
        const ipcClass = toplevel.lastIpcObject ? (toplevel.lastIpcObject["class"] || toplevel.lastIpcObject["initialClass"] || "") : "";
        const appId = waylandAppId.length > 0 ? waylandAppId : ipcClass;
        if (!appId || appId.length === 0)
            return "";

        const entry = DesktopEntries.heuristicLookup(appId);
        if (entry && entry.icon && entry.icon.length > 0) {
            const p = Quickshell.iconPath(entry.icon, true);
            if (p && p.length > 0)
                return p;
        }
        const direct = Quickshell.iconPath(appId, true);
        if (direct && direct.length > 0)
            return direct;
        const lower = Quickshell.iconPath(appId.toLowerCase(), true);
        if (lower && lower.length > 0)
            return lower;
        return "";
    }

    // 在工作区条上滚轮切换工作区
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: wheel => {
            if (wheel.angleDelta.y > 0)
                Hyprland.dispatch("workspace e-1");
            else if (wheel.angleDelta.y < 0)
                Hyprland.dispatch("workspace e+1");
        }
    }

    RowLayout {
        id: wsRow
        anchors.centerIn: parent
        spacing: 4

        Repeater {
            model: root.workspaceList

            delegate: Rectangle {
                id: wsBtn
                required property var modelData

                readonly property var ws: modelData
                readonly property var windows: (ws && ws.toplevels && ws.toplevels.values) ? ws.toplevels.values : []
                readonly property bool isEmpty: windows.length === 0
                readonly property bool isFocused: Boolean(ws && ws.focused)
                readonly property bool isActive: Boolean(ws && ws.active)
                readonly property bool isUrgent: Boolean(ws && ws.urgent)

                implicitWidth: wsInner.implicitWidth + 14
                implicitHeight: Theme.barHeight - 10
                radius: 7

                color: {
                    if (isUrgent)
                        return Qt.rgba(Theme.accentRed.r, Theme.accentRed.g, Theme.accentRed.b, 0.22);
                    if (isFocused)
                        return Theme.menuSelectedBg;
                    if (isActive || wsMouse.containsMouse)
                        return Theme.hoverBg;
                    return "transparent";
                }

                border.width: 1
                border.color: {
                    if (isUrgent)
                        return Qt.rgba(Theme.accentRed.r, Theme.accentRed.g, Theme.accentRed.b, 0.55);
                    if (isFocused)
                        return Theme.menuSelectedBorder;
                    if (isActive)
                        return Theme.panelCardBorder;
                    return "transparent";
                }

                opacity: (isEmpty && !isFocused && !wsMouse.containsMouse) ? 0.65 : 1.0

                Behavior on color { ColorAnimation { duration: 180 } }
                Behavior on border.color { ColorAnimation { duration: 180 } }
                Behavior on opacity { NumberAnimation { duration: 150 } }

                MouseArea {
                    id: wsMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor

                    onEntered: {
                        if (root.barWindow && wsBtn.ws) {
                            const count = wsBtn.windows.length;
                            const label = wsBtn.ws.name || String(wsBtn.ws.id);
                            root.barWindow.showTooltip(
                                wsBtn,
                                "Workspace " + label + " (" + count + (count === 1 ? " window)" : " windows)")
                            );
                        }
                    }
                    onExited: {
                        if (root.barWindow)
                            root.barWindow.hideTooltip(wsBtn);
                    }
                    onClicked: {
                        if (wsBtn.ws)
                            wsBtn.ws.activate();
                    }
                }

                RowLayout {
                    id: wsInner
                    anchors.centerIn: parent
                    spacing: 3

                    Text {
                        text: wsBtn.ws ? (wsBtn.ws.name || String(wsBtn.ws.id)) : ""
                        color: {
                            if (wsBtn.isUrgent)
                                return Theme.accentRed;
                            if (wsBtn.isFocused)
                                return Theme.menuSelectedText;
                            if (wsBtn.isEmpty)
                                return Theme.subtext;
                            return Theme.text;
                        }
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSize
                        font.weight: Font.DemiBold
                        verticalAlignment: Text.AlignVCenter
                    }

                    // 窗口应用图标列表（最多展示 6 个避免过宽）
                    Repeater {
                        model: wsBtn.windows.slice(0, 6)

                        delegate: Rectangle {
                            id: winBtn
                            required property var modelData
                            required property int index

                            readonly property string iconSource: root.resolveIcon(modelData)
                            readonly property bool winFocused: Boolean(modelData && modelData.activated)

                            Layout.leftMargin: index === 0 ? 4 : 0
                            implicitWidth: 22
                            implicitHeight: 20
                            radius: 5
                            color: winFocused
                                ? Theme.panelCardBg
                                : (winMouse.containsMouse ? Theme.hoverBg : "transparent")
                            border.width: winFocused ? 1 : 0
                            border.color: Theme.menuSelectedBorder
                            opacity: (winFocused || winMouse.containsMouse) ? 1.0 : 0.78

                            IconImage {
                                anchors.centerIn: parent
                                visible: winBtn.iconSource.length > 0
                                source: winBtn.iconSource
                                implicitSize: 16
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: winBtn.iconSource.length === 0
                                text: "󰣆"
                                color: winBtn.winFocused ? Theme.menuSelectedText : Theme.subtext
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                            }

                            MouseArea {
                                id: winMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor

                                onEntered: {
                                    if (root.barWindow && winBtn.modelData) {
                                        const title = winBtn.modelData.title || "";
                                        const appId = winBtn.modelData.wayland ? (winBtn.modelData.wayland.appId || "") : "";
                                        const tip = title.length > 0 ? title : (appId.length > 0 ? appId : "Window");
                                        root.barWindow.showTooltip(winBtn, tip);
                                    }
                                }
                                onExited: {
                                    if (root.barWindow)
                                        root.barWindow.hideTooltip(winBtn);
                                }
                                onClicked: mouse => {
                                    mouse.accepted = true;
                                    const tl = winBtn.modelData;
                                    if (!tl)
                                        return;
                                    if (tl.wayland) {
                                        tl.wayland.activate();
                                    } else if (tl.address && tl.address.length > 0) {
                                        const addr = tl.address.startsWith("0x") ? tl.address : ("0x" + tl.address);
                                        Hyprland.dispatch("focuswindow address:" + addr);
                                    }
                                }
                            }
                        }
                    }

                    // 若超过 6 个窗口，显示 +N 溢出角标
                    Text {
                        visible: wsBtn.windows.length > 6
                        text: "+" + (wsBtn.windows.length - 6)
                        color: Theme.accentLavender
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.bold: true
                        Layout.leftMargin: 2
                    }
                }
            }
        }
    }
}
