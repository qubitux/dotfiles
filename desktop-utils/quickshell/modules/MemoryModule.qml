import QtQuick
import Quickshell.Io
import "../theme"
import "../components"

// 内存占用监控（直接读取 /proc/meminfo，零子进程，每 5 秒刷新）
BarPill {
    id: root

    interactive: true
    property real usedGiB: 0.0
    property real totalGiB: 0.0
    property int usedPercent: 0

    tooltipText: "Memory Usage: " + usedPercent + "% (" + usedGiB.toFixed(1) + "/" + totalGiB.toFixed(1) + " GiB)"

    function parseMeminfo(content) {
        if (!content || content.length === 0)
            return;
        let totalKb = 0;
        let availKb = 0;
        const lines = content.split("\n");
        for (let i = 0; i < lines.length; i++) {
            const line = lines[i];
            if (line.startsWith("MemTotal:"))
                totalKb = parseInt(line.replace(/[^0-9]/g, ""), 10) || 0;
            else if (line.startsWith("MemAvailable:"))
                availKb = parseInt(line.replace(/[^0-9]/g, ""), 10) || 0;
            if (totalKb > 0 && availKb > 0)
                break;
        }
        if (totalKb > 0) {
            const usedKb = Math.max(0, totalKb - availKb);
            root.totalGiB = totalKb / (1024 * 1024);
            root.usedGiB = usedKb / (1024 * 1024);
            root.usedPercent = Math.round((usedKb / totalKb) * 100);
        }
    }

    Text {
        text: "󰍛  " + root.usedGiB.toFixed(1) + "/" + root.totalGiB.toFixed(1) + " GiB"
        color: Theme.accentMauve
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        verticalAlignment: Text.AlignVCenter
    }

    FileView {
        id: memFile
        path: "/proc/meminfo"
        preload: true
        printErrors: false
        onLoaded: root.parseMeminfo(memFile.text())
    }

    Timer {
        interval: 5000
        running: true
        repeat: true
        onTriggered: memFile.reload()
    }
}
