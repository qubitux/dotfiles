import QtQuick
import Quickshell.Io
import "../theme"
import "../components"

// 屏幕背光模块（对齐 waybar backlight：无背光设备自动隐藏，滚轮 +/-1%，左键 100%，右键 0%）
BarPill {
    id: root

    property bool available: false
    property int percent: 0

    readonly property var icons: ["󰃝", "󰃞", "󰃟"]
    readonly property string currentIcon: {
        const idx = Math.min(icons.length - 1, Math.max(0, Math.floor((percent / 100) * icons.length)));
        return icons[idx];
    }

    visible: available
    tooltipText: "Brightness: " + percent + "%\nScroll: ±1% · LMB: 100% · RMB: 0%"

    function refresh() {
        if (!readProc.running)
            readProc.running = true;
    }

    function adjust(arg) {
        adjProc.running = false;
        adjProc.command = ["brightnessctl", "s", arg];
        adjProc.running = true;
    }

    Text {
        text: root.percent + "% " + root.currentIcon
        color: Theme.accentSky
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: adjust("100%")
    onRightClicked: adjust("0")
    onWheelUp: adjust("1%+")
    onWheelDown: adjust("1%-")

    Process {
        id: readProc
        command: ["bash", "-c", "b=$(brightnessctl -m 2>/dev/null | head -n1); [ -n \"$b\" ] && echo \"$b\""]
        running: true
        stdout: StdioCollector {
            onStreamFinished: {
                const line = text.trim();
                if (line.length === 0) {
                    root.available = false;
                    return;
                }
                // brightnessctl -m 格式: device,class,current,percent%,max
                const parts = line.split(",");
                if (parts.length >= 4) {
                    const pct = parseInt(parts[3].replace("%", ""), 10);
                    if (!isNaN(pct)) {
                        root.available = true;
                        root.percent = Math.max(0, Math.min(100, pct));
                        return;
                    }
                }
                root.available = false;
            }
        }
    }

    Process {
        id: adjProc
        onExited: root.refresh()
    }

    Timer {
        interval: 3000
        running: true
        repeat: true
        onTriggered: root.refresh()
    }
}
