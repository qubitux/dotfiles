import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Networking
import "../theme"
import "../components"

// 网络状态模块（优先使用 Quickshell.Networking，附带 IP/CIDR 详情提示，点击打开 nm-connection-editor）
BarPill {
    id: root

    property string cachedIp: ""
    property string cachedIfname: ""

    readonly property var wifiIcons: ["󰤯", "󰤟", "󰤢", "󰤥", "󰤨"]

    readonly property var activeDevice: {
        const devs = Networking.devices.values || [];
        let wifiDev = null;
        for (let i = 0; i < devs.length; i++) {
            const d = devs[i];
            if (!d || !d.connected)
                continue;
            if (d.type === DeviceType.Wired)
                return d;
            if (d.type === DeviceType.Wifi && !wifiDev)
                wifiDev = d;
        }
        return wifiDev;
    }

    readonly property var activeWifiNetwork: {
        const dev = activeDevice;
        if (!dev || dev.type !== DeviceType.Wifi || !dev.networks)
            return null;
        const nets = dev.networks.values || [];
        for (let i = 0; i < nets.length; i++) {
            if (nets[i] && nets[i].connected)
                return nets[i];
        }
        return null;
    }

    readonly property bool isConnected: activeDevice !== null
    readonly property bool isWired: activeDevice !== null && activeDevice.type === DeviceType.Wired
    readonly property bool isWifi: activeDevice !== null && activeDevice.type === DeviceType.Wifi
    readonly property int wifiStrengthPct: activeWifiNetwork
        ? Math.round(Math.max(0, Math.min(1, activeWifiNetwork.signalStrength)) * 100)
        : 0

    readonly property string iconGlyph: {
        if (!isConnected)
            return "󰤭";
        if (isWired)
            return "󰈁";
        const idx = Math.min(wifiIcons.length - 1, Math.floor((wifiStrengthPct / 100) * wifiIcons.length));
        return wifiIcons[idx];
    }

    tooltipText: {
        if (!isConnected)
            return "Network: Disconnected";
        const ifname = activeDevice.name || cachedIfname || "unknown";
        const ipLine = cachedIp.length > 0 ? ("\nIP: " + cachedIp) : "";
        if (isWired)
            return "Ethernet: " + ifname + ipLine;
        const essid = activeWifiNetwork ? (activeWifiNetwork.name || "Unknown") : "Unknown";
        return "Wi-Fi: " + essid + " (" + wifiStrengthPct + "%)\nInterface: " + ifname + ipLine;
    }

    onActiveDeviceChanged: refreshIp()

    function refreshIp() {
        if (!isConnected) {
            cachedIp = "";
            cachedIfname = "";
            return;
        }
        const devName = activeDevice ? activeDevice.name : "";
        ipProc.running = false;
        ipProc.command = [
            "bash", "-c",
            "dev=\"$1\"; " +
            "if [ -n \"$dev\" ]; then " +
            "  ip -o -4 addr show dev \"$dev\" 2>/dev/null | awk '{print $2, $4; exit}'; " +
            "else " +
            "  ip -o -4 addr show scope global 2>/dev/null | awk '{print $2, $4; exit}'; " +
            "fi",
            "_", devName
        ];
        ipProc.running = true;
    }

    Text {
        text: root.iconGlyph
        color: root.isConnected ? Theme.accentSky : Theme.accentRed
        font.family: Theme.fontFamily
        font.pixelSize: 14
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (root.barWindow)
            root.barWindow.closePopups();
        Quickshell.execDetached(["nm-connection-editor"]);
    }

    Process {
        id: ipProc
        stdout: StdioCollector {
            onStreamFinished: {
                const parts = text.trim().split(/\s+/);
                if (parts.length >= 2) {
                    root.cachedIfname = parts[0];
                    root.cachedIp = parts[1];
                } else {
                    root.cachedIp = "";
                }
            }
        }
    }

    Timer {
        interval: 15000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: root.refreshIp()
    }
}
