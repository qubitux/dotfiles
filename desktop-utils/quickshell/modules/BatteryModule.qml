import QtQuick
import Quickshell
import Quickshell.Services.UPower
import "../theme"
import "../components"

// 电池状态与电源菜单模块（对齐 waybar battery + power_menu.xml；无电池台式机自动展示电源按钮）
BarPill {
    id: root

    readonly property var dev: UPower.displayDevice
    readonly property bool hasBattery: dev !== null && dev.isPresent && dev.isLaptopBattery
    readonly property int capacity: hasBattery ? Math.round(Math.max(0, Math.min(1, dev.percentage)) * 100) : 100
    readonly property bool isCharging: hasBattery && (
        dev.state === UPowerDeviceState.Charging
        || dev.state === UPowerDeviceState.PendingCharge
    )
    readonly property bool isFull: hasBattery && (
        dev.state === UPowerDeviceState.FullyCharged || capacity >= 99
    )
    readonly property bool isWarning: hasBattery && !isCharging && capacity <= 30 && capacity > 15
    readonly property bool isCritical: hasBattery && !isCharging && capacity <= 15
    readonly property bool menuOpen: barWindow !== null && barWindow.activePopup === "power-menu"

    readonly property var defaultIcons: ["󰂎", "󰁺", "󰁻", "󰁼", "󰁽", "󰁾", "󰁿", "󰂀", "󰂁", "󰂂", "󰁹"]
    readonly property var chargingIcons: ["󰢟", "󰢜", "󰂆", "󰂇", "󰂈", "󰢝", "󰂉", "󰢞", "󰂊", "󰂋", "󰂅"]

    activeHighlight: menuOpen

    readonly property string iconGlyph: {
        if (!hasBattery)
            return "⏻";
        if (isFull && !isCharging)
            return "󰁹";
        const idx = Math.min(10, Math.max(0, Math.round(capacity / 10)));
        return isCharging ? chargingIcons[idx] : defaultIcons[idx];
    }

    function formatDuration(seconds) {
        if (!seconds || seconds <= 0)
            return "";
        const h = Math.floor(seconds / 3600);
        const m = Math.floor((seconds % 3600) / 60);
        if (h > 0)
            return h + "h " + m + "m";
        return m + "m";
    }

    tooltipText: {
        if (!hasBattery)
            return "Power Menu\nLeft-click: Open Power Menu";
        let lines = ["Battery: " + capacity + "%"];
        if (isCharging && dev.timeToFull > 0)
            lines.push("Time to full: " + formatDuration(dev.timeToFull));
        else if (!isCharging && dev.timeToEmpty > 0)
            lines.push("Time remaining: " + formatDuration(dev.timeToEmpty));
        if (dev.changeRate > 0)
            lines.push("Power: " + dev.changeRate.toFixed(1) + "W");
        if (dev.healthSupported && dev.healthPercentage > 0)
            lines.push("Health: " + Math.round(dev.healthPercentage) + "%");
        lines.push("Left-click: Power Menu");
        return lines.join("\n");
    }

    Text {
        text: root.hasBattery ? (root.iconGlyph + "  " + root.capacity + "%") : "⏻"
        color: {
            if (root.isCritical)
                return Theme.accentRed;
            if (root.isWarning)
                return Theme.accentYellow;
            return Theme.accentGreen;
        }
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        font.bold: root.isCritical
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (root.barWindow)
            root.barWindow.togglePopup("power-menu");
    }

    ContextMenuPopup {
        parentBar: root.barWindow
        targetItem: root
        visible: root.menuOpen
        onDismissed: {
            if (root.barWindow && root.barWindow.activePopup === "power-menu")
                root.barWindow.closePopups();
        }
        menuItems: [
            {
                label: "󰤄  Suspend",
                action: () => Quickshell.execDetached(["systemctl", "suspend"])
            },
            {
                label: "󰌾  Lock Screen",
                action: () => Quickshell.execDetached(["bash", "-c", "command -v hyprlock >/dev/null 2>&1 && exec hyprlock || exec swaylock -f"])
            },
            {
                label: "󰍃  Logout",
                action: () => Quickshell.execDetached([
                    "bash", "-c",
                    "if [ -n \"${HYPRLAND_INSTANCE_SIGNATURE:-}\" ]; then hyprctl dispatch exit; " +
                    "elif command -v niri >/dev/null 2>&1 && [ -n \"${NIRI_SOCKET:-}\" ]; then niri msg action quit --skip-confirmation; " +
                    "else loginctl terminate-user \"$USER\"; fi"
                ])
            },
            { separator: true },
            {
                label: "󰜉  Reboot",
                action: () => Quickshell.execDetached(["systemctl", "reboot"])
            },
            {
                label: "⏻  Shutdown",
                accentColor: Theme.accentRed,
                action: () => Quickshell.execDetached(["systemctl", "poweroff"])
            }
        ]
    }
}
