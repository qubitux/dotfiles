import QtQuick
import Quickshell
import "../theme"
import "../components"

// 居中时钟模块（对齐 waybar clock：左键日历与媒体弹窗，右键菜单）
BarPill {
    id: root

    readonly property bool calendarOpen: barWindow !== null && barWindow.activePopup === "calendar"
    readonly property bool menuOpen: barWindow !== null && barWindow.activePopup === "clock-menu"

    activeHighlight: calendarOpen || menuOpen

    SystemClock {
        id: clock
        precision: SystemClock.Seconds
    }

    tooltipText: Qt.formatDateTime(clock.date, "yyyy-MM-dd dddd HH:mm:ss")
        + "\nLeft-click: Calendar & Media\nRight-click: Menu (Google Calendar)"

    Text {
        text: "󰥔  " + Qt.formatDateTime(clock.date, "MM-dd ddd HH:mm")
        color: Theme.accentPink
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        font.bold: true
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (root.barWindow)
            root.barWindow.togglePopup("calendar");
    }

    onRightClicked: {
        if (root.barWindow)
            root.barWindow.togglePopup("clock-menu");
    }

    CalendarPopup {
        parentBar: root.barWindow
        targetItem: root
        currentNow: clock.date
        visible: root.calendarOpen
        onDismissed: {
            if (root.barWindow && root.barWindow.activePopup === "calendar")
                root.barWindow.closePopups();
        }
    }

    ContextMenuPopup {
        parentBar: root.barWindow
        targetItem: root
        visible: root.menuOpen
        onDismissed: {
            if (root.barWindow && root.barWindow.activePopup === "clock-menu")
                root.barWindow.closePopups();
        }
        menuItems: [
            {
                label: "󰃭  Open Google Calendar",
                action: () => Quickshell.execDetached(["xdg-open", "https://calendar.google.com"])
            },
            { separator: true },
            {
                label: "󰃰  Calendar & Media Panel",
                action: () => {
                    if (root.barWindow)
                        root.barWindow.openPopup("calendar");
                }
            }
        ]
    }
}
