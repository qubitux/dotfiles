import QtQuick
import "../theme"
import "../components"

// 昼夜主题切换按钮（对齐 waybar custom/theme：左键切换昼夜，右键恢复自动跟随）
BarPill {
    id: root

    tooltipText: (Theme.isDay ? "Theme: Day (Catppuccin Latte)" : "Theme: Night (Catppuccin Mocha)")
        + "\nMode: " + (Theme.themeMode === "manual" ? "Manual (resets next sunrise/sunset)" : "Auto (gammastep / clock)")
        + "\nLeft-click: Toggle day/night\nRight-click: Reset to auto"

    Text {
        text: Theme.isDay ? "󰖨" : "󰖔"
        color: Theme.isDay ? Theme.accentYellow : Theme.accentLavender
        font.family: Theme.fontFamily
        font.pixelSize: 14
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: Theme.toggleTheme()
    onRightClicked: Theme.resetAutoTheme()
}
