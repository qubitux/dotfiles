pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

// Catppuccin Mocha (Night) / Catppuccin Latte (Day) 琉璃半透明渐变配色
// 与 ~/.local/state/waybar/theme-state 及 ~/.config/waybar/scripts/theme.sh 实时同步
Singleton {
    id: root

    readonly property string homeDir: Quickshell.env("HOME")
    readonly property string stateDir: {
        const xdg = Quickshell.env("XDG_STATE_HOME");
        return (xdg && xdg.length > 0 ? xdg : homeDir + "/.local/state") + "/waybar";
    }
    readonly property string configDir: {
        const xdg = Quickshell.env("XDG_CONFIG_HOME");
        return (xdg && xdg.length > 0 ? xdg : homeDir + "/.config");
    }
    readonly property string themeStatePath: stateDir + "/theme-state"
    readonly property string themeScriptPath: configDir + "/waybar/scripts/theme.sh"

    property bool isDay: false
    property string themeMode: "auto" // "auto" | "manual"

    // ---- 字体与尺寸（对齐 waybar/style.css）----
    readonly property string fontFamily: "JetBrainsMono Nerd Font"
    readonly property int fontSize: 13
    readonly property int tooltipFontSize: 12
    readonly property int barHeight: 36
    readonly property int barRadius: 12
    readonly property int moduleRadius: 8
    readonly property int cardRadius: 9

    // ---- 顶栏半透明渐变背景与边框 ----
    readonly property color barBgStart:    isDay ? Qt.rgba(214/255, 230/255, 255/255, 0.72) : Qt.rgba(20/255, 25/255, 48/255, 0.72)
    readonly property color barBgMid:      isDay ? Qt.rgba(244/255, 242/255, 252/255, 0.68) : Qt.rgba(34/255, 26/255, 56/255, 0.66)
    readonly property color barBgEnd:      isDay ? Qt.rgba(235/255, 224/255, 255/255, 0.72) : Qt.rgba(18/255, 36/255, 52/255, 0.72)
    readonly property color barBorder:     isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.34) : Qt.rgba(166/255, 186/255, 255/255, 0.24)
    readonly property color barHighlight:  isDay ? Qt.rgba(255/255, 255/255, 255/255, 0.68) : Qt.rgba(205/255, 214/255, 244/255, 0.18)
    readonly property color barShadow:     isDay ? Qt.rgba(76/255, 79/255, 105/255, 0.14)   : Qt.rgba(8/255, 10/255, 20/255, 0.36)

    // ---- 弹窗与卡片 ----
    readonly property color panelBgStart:    isDay ? Qt.rgba(220/255, 234/255, 255/255, 0.88) : Qt.rgba(20/255, 25/255, 48/255, 0.88)
    readonly property color panelBgMid:      isDay ? Qt.rgba(245/255, 243/255, 252/255, 0.86) : Qt.rgba(34/255, 26/255, 56/255, 0.86)
    readonly property color panelBgEnd:      isDay ? Qt.rgba(238/255, 228/255, 255/255, 0.88) : Qt.rgba(18/255, 36/255, 52/255, 0.88)
    readonly property color panelCardBg:     isDay ? Qt.rgba(255/255, 255/255, 255/255, 0.42) : Qt.rgba(49/255, 52/255, 74/255, 0.44)
    readonly property color panelCardBorder: isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.24) : Qt.rgba(180/255, 190/255, 254/255, 0.20)

    // ---- 文本与交互态 ----
    readonly property color text:          isDay ? "#3b3e57" : "#cdd6f4"
    readonly property color subtext:       isDay ? "#666980" : "#a6adc8"
    readonly property color hoverBg:       isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.14) : Qt.rgba(180/255, 190/255, 254/255, 0.14)

    readonly property color tooltipBorder: isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.40) : Qt.rgba(137/255, 180/255, 250/255, 0.42)

    // ---- 菜单与选中态 ----
    readonly property color menuBorder:         isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.30) : Qt.rgba(180/255, 190/255, 254/255, 0.24)
    readonly property color menuText:           isDay ? "#3b3e57" : "#cdd6f4"
    readonly property color menuSubtext:        isDay ? "#6c6f85" : "#9399b2"
    readonly property color menuSelectedBg:     isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.20) : Qt.rgba(137/255, 180/255, 250/255, 0.22)
    readonly property color menuSelectedBorder: isDay ? Qt.rgba(114/255, 135/255, 253/255, 0.42) : Qt.rgba(137/255, 180/255, 250/255, 0.38)
    readonly property color menuSelectedText:   isDay ? "#1e2340" : "#eef4ff"

    // ---- 主题强调色 ----
    readonly property color accentBlue:     isDay ? "#1e66f5" : "#89b4fa"
    readonly property color accentGreen:    isDay ? "#40a02b" : "#a6e3a1"
    readonly property color accentYellow:   isDay ? "#df8e1d" : "#f9e2af"
    readonly property color accentSky:      isDay ? "#04a5e5" : "#89dceb"
    readonly property color accentMauve:    isDay ? "#8839ef" : "#cba6f7"
    readonly property color accentPink:     isDay ? "#d63384" : "#f5c2e7"
    readonly property color accentTeal:     isDay ? "#179299" : "#94e2d5"
    readonly property color accentRed:      isDay ? "#d20f39" : "#f38ba8"
    readonly property color accentLavender: isDay ? "#7287fd" : "#b4befe"

    function parseStateText(content) {
        if (!content || content.trim().length === 0)
            return false;
        let foundTheme = false;
        const lines = content.split("\n");
        for (let i = 0; i < lines.length; i++) {
            const line = lines[i].trim();
            if (line.startsWith("THEME=")) {
                const val = line.slice(6).trim();
                if (val === "day" || val === "night") {
                    root.isDay = (val === "day");
                    foundTheme = true;
                }
            } else if (line.startsWith("MODE=")) {
                const val = line.slice(5).trim();
                if (val === "auto" || val === "manual")
                    root.themeMode = val;
            }
        }
        return foundTheme;
    }

    function applyFallbackByClock() {
        const hour = new Date().getHours();
        root.isDay = (hour >= 7 && hour < 19);
        root.themeMode = "auto";
    }

    function toggleTheme() {
        // 立即响应 UI，同时若存在 waybar theme.sh 则同步写回状态（联动 Rofi / Fuzzel / Waybar）
        root.isDay = !root.isDay;
        root.themeMode = "manual";
        toggleProc.running = false;
        toggleProc.command = [
            "bash", "-c",
            "if [ -x \"$1\" ]; then \"$1\" --toggle; fi",
            "_", root.themeScriptPath
        ];
        toggleProc.running = true;
    }

    function resetAutoTheme() {
        root.themeMode = "auto";
        toggleProc.running = false;
        toggleProc.command = [
            "bash", "-c",
            "if [ -x \"$1\" ]; then \"$1\" --auto; fi",
            "_", root.themeScriptPath
        ];
        toggleProc.running = true;
        applyFallbackByClock();
    }

    FileView {
        id: stateFile
        path: root.themeStatePath
        preload: true
        watchChanges: true
        printErrors: false

        onLoaded: {
            if (!root.parseStateText(stateFile.text()))
                root.applyFallbackByClock();
        }
        onLoadFailed: root.applyFallbackByClock()
        onFileChanged: stateFile.reload()
    }

    Process {
        id: toggleProc
        onExited: stateFile.reload()
    }
}
