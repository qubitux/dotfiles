pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Quickshell.Services.Mpris
import "../theme"
import "../components"

// 顶栏时钟点击弹出的琉璃日历与媒体控制中心
GlassPopup {
    id: root

    property date currentNow: new Date()
    property int viewYear: currentNow.getFullYear()
    property int viewMonth: currentNow.getMonth() // 0-11

    popupPadding: 14

    function resetToToday() {
        const now = new Date();
        viewYear = now.getFullYear();
        viewMonth = now.getMonth();
    }

    function shiftMonth(delta) {
        let m = viewMonth + delta;
        let y = viewYear;
        while (m < 0) {
            m += 12;
            y -= 1;
        }
        while (m > 11) {
            m -= 12;
            y += 1;
        }
        viewYear = y;
        viewMonth = m;
    }

    // 生成 42 格（6 周 x 7 天，周一起始）的月历网格
    readonly property var calendarCells: {
        const firstDay = new Date(viewYear, viewMonth, 1);
        const startOffset = (firstDay.getDay() + 6) % 7; // Monday = 0
        const daysInMonth = new Date(viewYear, viewMonth + 1, 0).getDate();
        const prevMonthDays = new Date(viewYear, viewMonth, 0).getDate();
        const todayY = currentNow.getFullYear();
        const todayM = currentNow.getMonth();
        const todayD = currentNow.getDate();

        let cells = [];
        for (let i = 0; i < 42; i++) {
            const dNum = i - startOffset + 1;
            let day, inMonth, isToday = false;
            if (dNum <= 0) {
                day = prevMonthDays + dNum;
                inMonth = false;
            } else if (dNum > daysInMonth) {
                day = dNum - daysInMonth;
                inMonth = false;
            } else {
                day = dNum;
                inMonth = true;
                isToday = (viewYear === todayY && viewMonth === todayM && day === todayD);
            }
            cells.push({
                day: day,
                inMonth: inMonth,
                isToday: isToday,
                isWeekend: (i % 7) >= 5
            });
        }
        return cells;
    }

    readonly property var activePlayer: {
        const list = Mpris.players.values || [];
        let fallback = null;
        for (let i = 0; i < list.length; i++) {
            const p = list[i];
            if (!p)
                continue;
            if (p.playbackState === MprisPlaybackState.Playing)
                return p;
            if (p.playbackState === MprisPlaybackState.Paused && !fallback)
                fallback = p;
        }
        return fallback;
    }

    onVisibleChanged: {
        if (visible)
            resetToToday();
    }

    ColumnLayout {
        width: 280
        spacing: 10

        // 顶部实时时钟与日期摘要
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Text {
                text: Qt.formatDateTime(root.currentNow, "HH:mm:ss")
                color: Theme.accentPink
                font.family: Theme.fontFamily
                font.pixelSize: 22
                font.bold: true
            }

            Text {
                text: Qt.formatDateTime(root.currentNow, "yyyy-MM-dd  dddd")
                color: Theme.subtext
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }

        // 月份导航栏
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                implicitWidth: 28
                implicitHeight: 26
                radius: 7
                color: prevMouse.containsMouse ? Theme.hoverBg : Theme.panelCardBg
                border.width: 1
                border.color: Theme.panelCardBorder

                Text {
                    anchors.centerIn: parent
                    text: "󰅁"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                }

                MouseArea {
                    id: prevMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.shiftMonth(-1)
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 26
                radius: 7
                color: todayMouse.containsMouse ? Theme.hoverBg : "transparent"

                Text {
                    anchors.centerIn: parent
                    text: root.viewYear + " - " + String(root.viewMonth + 1).padStart(2, "0")
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    font.bold: true
                }

                MouseArea {
                    id: todayMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.resetToToday()
                }
            }

            Rectangle {
                implicitWidth: 28
                implicitHeight: 26
                radius: 7
                color: nextMouse.containsMouse ? Theme.hoverBg : Theme.panelCardBg
                border.width: 1
                border.color: Theme.panelCardBorder

                Text {
                    anchors.centerIn: parent
                    text: "󰅂"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                }

                MouseArea {
                    id: nextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.shiftMonth(1)
                }
            }
        }

        // 星期表头
        GridLayout {
            Layout.fillWidth: true
            columns: 7
            rowSpacing: 2
            columnSpacing: 2

            Repeater {
                model: ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"]

                delegate: Text {
                    required property string modelData
                    required property int index

                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData
                    color: index >= 5 ? Theme.accentPink : Theme.subtext
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                }
            }
        }

        // 日期格子
        GridLayout {
            Layout.fillWidth: true
            columns: 7
            rowSpacing: 3
            columnSpacing: 3

            Repeater {
                model: root.calendarCells

                delegate: Rectangle {
                    id: dayCell
                    required property var modelData

                    Layout.fillWidth: true
                    implicitHeight: 26
                    radius: 7
                    color: dayCell.modelData.isToday ? Theme.menuSelectedBg : "transparent"
                    border.width: dayCell.modelData.isToday ? 1 : 0
                    border.color: Theme.menuSelectedBorder

                    Text {
                        anchors.centerIn: parent
                        text: String(dayCell.modelData.day)
                        color: {
                            if (dayCell.modelData.isToday)
                                return Theme.menuSelectedText;
                            if (!dayCell.modelData.inMonth)
                                return Theme.menuSubtext;
                            if (dayCell.modelData.isWeekend)
                                return Theme.accentLavender;
                            return Theme.text;
                        }
                        opacity: dayCell.modelData.inMonth ? 1.0 : 0.45
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.bold: dayCell.modelData.isToday
                    }
                }
            }
        }

        // 媒体控制卡片（有活跃播放器时自动展示）
        Rectangle {
            visible: root.activePlayer !== null
            Layout.fillWidth: true
            implicitHeight: mediaCol.implicitHeight + 16
            radius: 10
            color: Theme.panelCardBg
            border.width: 1
            border.color: Theme.panelCardBorder

            ColumnLayout {
                id: mediaCol
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6

                Text {
                    Layout.fillWidth: true
                    text: root.activePlayer ? (root.activePlayer.trackTitle || root.activePlayer.identity || "Media") : ""
                    color: Theme.accentMauve
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    visible: text.length > 0
                    Layout.fillWidth: true
                    text: root.activePlayer ? (root.activePlayer.trackArtist || "") : ""
                    color: Theme.subtext
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 14

                    Repeater {
                        model: [
                            { icon: "󰒮", enabled: root.activePlayer && root.activePlayer.canGoPrevious, fn: () => root.activePlayer.previous() },
                            { icon: (root.activePlayer && root.activePlayer.playbackState === MprisPlaybackState.Playing) ? "󰏤" : "󰐊", enabled: root.activePlayer && root.activePlayer.canTogglePlaying, fn: () => root.activePlayer.togglePlaying() },
                            { icon: "󰒭", enabled: root.activePlayer && root.activePlayer.canGoNext, fn: () => root.activePlayer.next() }
                        ]

                        delegate: Rectangle {
                            id: mediaBtn
                            required property var modelData
                            implicitWidth: 32
                            implicitHeight: 26
                            radius: 7
                            color: mediaBtnMouse.containsMouse ? Theme.hoverBg : "transparent"

                            Text {
                                anchors.centerIn: parent
                                text: mediaBtn.modelData.icon
                                color: mediaBtn.modelData.enabled ? Theme.text : Theme.menuSubtext
                                font.family: Theme.fontFamily
                                font.pixelSize: 15
                            }

                            MouseArea {
                                id: mediaBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: Boolean(mediaBtn.modelData.enabled)
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: mediaBtn.modelData.fn()
                            }
                        }
                    }
                }
            }
        }
    }
}
