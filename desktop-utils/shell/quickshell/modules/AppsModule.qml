import QtQuick
import Quickshell
import "../theme"
import "../components"

// 左上角应用程序启动器按钮（复用 waybar/scripts/launcher.sh，自动回退 rofi / fuzzel / hyprlauncher）
BarPill {
    id: root

    tooltipText: "Application Launcher"

    Text {
        text: "󰀻"
        color: Theme.accentBlue
        font.family: Theme.fontFamily
        font.pixelSize: 15
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (root.barWindow)
            root.barWindow.closePopups();
        Quickshell.execDetached([
            "bash", "-c",
            "if [ -x \"$HOME/.config/waybar/scripts/launcher.sh\" ]; then exec \"$HOME/.config/waybar/scripts/launcher.sh\"; " +
            "elif command -v rofi >/dev/null 2>&1; then exec rofi -show drun; " +
            "elif command -v fuzzel >/dev/null 2>&1; then exec fuzzel; " +
            "elif command -v hyprlauncher >/dev/null 2>&1; then exec hyprlauncher; fi"
        ]);
    }
}
