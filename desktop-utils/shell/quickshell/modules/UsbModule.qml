import QtQuick
import Quickshell
import Quickshell.Io
import "../theme"
import "../components"

// 可移动 USB 设备监控与点击打开挂载点菜单（对齐 waybar/scripts/usb.sh）
BarPill {
    id: root

    property var mountPoints: []

    readonly property bool hasDevices: mountPoints.length > 0
    readonly property bool menuOpen: barWindow !== null && barWindow.activePopup === "usb-menu"

    activeHighlight: menuOpen

    tooltipText: hasDevices
        ? ("USB: " + mountPoints.length + " mounted (" + mountPoints.join(", ") + ")\nLeft-click: Open device menu")
        : "USB: No mounted devices"

    Text {
        text: root.hasDevices ? ("󰕓  " + root.mountPoints.length) : "󰕓"
        color: root.hasDevices ? Theme.accentYellow : Theme.subtext
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (!hasDevices) {
            Quickshell.execDetached(["notify-send", "USB", "No mounted USB devices"]);
            return;
        }
        if (root.barWindow)
            root.barWindow.togglePopup("usb-menu");
    }

    ContextMenuPopup {
        parentBar: root.barWindow
        targetItem: root
        visible: root.menuOpen && root.hasDevices
        minMenuWidth: 230
        onDismissed: {
            if (root.barWindow && root.barWindow.activePopup === "usb-menu")
                root.barWindow.closePopups();
        }
        menuItems: root.mountPoints.map(mp => ({
            label: "󰕓  " + mp,
            action: () => Quickshell.execDetached(["xdg-open", mp])
        }))
    }

    Process {
        id: usbProc
        command: ["bash", "-c", "lsblk -rno NAME,TRAN,MOUNTPOINT 2>/dev/null | awk '$2 == \"usb\" && $3 != \"\" {print $3}'"]
        running: true
        stdout: StdioCollector {
            onStreamFinished: {
                const lines = text.split("\n").map(l => l.trim()).filter(l => l.length > 0);
                root.mountPoints = lines;
            }
        }
    }

    Timer {
        interval: 10000
        running: true
        repeat: true
        onTriggered: {
            if (!usbProc.running)
                usbProc.running = true;
        }
    }
}
