import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Wayland
import "./theme"
import "./components"
import "./modules"

// 悬浮玻璃拟态顶栏（模仿 desktop-utils/waybar 的三段式布局、昼夜琉璃视觉与交互）
PanelWindow {
    id: bar

    // 当前打开的弹窗名称（同一时刻仅允许打开一个弹窗）
    property string activePopup: ""

    WlrLayershell.namespace: "quickshell-bar"
    WlrLayershell.layer: WlrLayer.Top

    anchors {
        top: true
        left: true
        right: true
    }

    margins {
        top: 6
        left: 8
        right: 8
    }

    implicitHeight: Theme.barHeight
    exclusionMode: ExclusionMode.Auto
    color: "transparent"

    function openPopup(name) {
        hideTooltipNow();
        activePopup = name;
    }

    function togglePopup(name) {
        hideTooltipNow();
        activePopup = (activePopup === name) ? "" : name;
    }

    function closePopups() {
        activePopup = "";
    }

    function showTooltip(item, text) {
        if (activePopup.length > 0 || !item || !text || text.length === 0)
            return;
        tooltipDelay.pendingItem = item;
        tooltipDelay.pendingText = text;
        if (sharedTooltip.showing) {
            sharedTooltip.targetItem = item;
            sharedTooltip.text = text;
        } else {
            tooltipDelay.restart();
        }
    }

    function updateTooltipText(item, text) {
        if (sharedTooltip.targetItem === item)
            sharedTooltip.text = text;
        if (tooltipDelay.pendingItem === item)
            tooltipDelay.pendingText = text;
    }

    function hideTooltip(item) {
        if (tooltipDelay.pendingItem === item) {
            tooltipDelay.stop();
            tooltipDelay.pendingItem = null;
        }
        if (sharedTooltip.targetItem === item)
            hideTooltipNow();
    }

    function hideTooltipNow() {
        tooltipDelay.stop();
        tooltipDelay.pendingItem = null;
        sharedTooltip.showing = false;
        sharedTooltip.targetItem = null;
    }

    Timer {
        id: tooltipDelay
        property var pendingItem: null
        property string pendingText: ""
        interval: 150
        repeat: false
        onTriggered: {
            if (bar.activePopup.length === 0 && pendingItem && pendingText.length > 0) {
                sharedTooltip.targetItem = pendingItem;
                sharedTooltip.text = pendingText;
                sharedTooltip.showing = true;
            }
        }
    }

    BarTooltip {
        id: sharedTooltip
        parentBar: bar
    }

    // 空白区域右键菜单锚点
    Item {
        id: barMenuAnchor
        y: 0
        width: 1
        height: bar.height
    }

    ContextMenuPopup {
        id: barContextMenu
        parentBar: bar
        targetItem: barMenuAnchor
        visible: bar.activePopup === "bar-menu"
        onDismissed: {
            if (bar.activePopup === "bar-menu")
                bar.closePopups();
        }
        menuItems: [
            {
                label: "󰔎  Toggle Day / Night Theme",
                action: () => Theme.toggleTheme()
            },
            {
                label: "󰖔  Reset Theme to Auto",
                action: () => Theme.resetAutoTheme()
            },
            { separator: true },
            {
                label: "󰑓  Reload Quickshell",
                action: () => Quickshell.reload(false)
            }
        ]
    }

    // 顶栏主体胶囊容器
    Rectangle {
        id: barSurface
        anchors.fill: parent
        radius: Theme.barRadius
        border.width: 1
        border.color: Theme.barBorder

        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Theme.barBgStart }
            GradientStop { position: 0.5; color: Theme.barBgMid }
            GradientStop { position: 1.0; color: Theme.barBgEnd }
        }

        // 顶部柔和内高光（模拟 waybar box-shadow inset 0 1px 0 0 @bar-highlight）
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: Theme.barRadius
            anchors.rightMargin: Theme.barRadius
            anchors.topMargin: 1
            height: 1
            color: Theme.barHighlight
        }

        // 空白区域点击 / 右键菜单监听
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => {
                if (mouse.button === Qt.RightButton) {
                    barMenuAnchor.x = Math.max(8, Math.min(barSurface.width - 8, mouse.x));
                    bar.togglePopup("bar-menu");
                } else {
                    bar.closePopups();
                }
            }
        }

        // ---- 左侧模块区：应用启动器 / 工作区与窗口图标 / MPRIS ----
        RowLayout {
            id: leftZone
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 4
            spacing: 6

            AppsModule {
                barWindow: bar
            }

            WorkspacesModule {
                barWindow: bar
                screen: bar.screen
            }

            MprisModule {
                barWindow: bar
            }
        }

        // ---- 居中模块区（固定居中）：时钟 + 日历与媒体中心 ----
        ClockModule {
            id: centerZone
            anchors.centerIn: parent
            barWindow: bar
        }

        // ---- 右侧模块区：托盘 / 背光 / USB / 网络 / 内存 / 音频 / 昼夜主题 / 电池电源 ----
        RowLayout {
            id: rightZone
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 4
            spacing: 4

            TrayModule {
                barWindow: bar
            }

            BacklightModule {
                barWindow: bar
            }

            UsbModule {
                barWindow: bar
            }

            NetworkModule {
                barWindow: bar
            }

            MemoryModule {
                barWindow: bar
            }

            AudioModule {
                barWindow: bar
            }

            ThemeModule {
                barWindow: bar
            }

            BatteryModule {
                barWindow: bar
            }
        }
    }
}
