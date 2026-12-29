import QtQuick
import Quickshell.Services.Mpris
import "../theme"
import "../components"

// MPRIS 媒体状态胶囊（对齐 waybar/scripts/mpris.sh：优先 Playing，其次 Paused，无有效曲目自动隐藏）
BarPill {
    id: root

    cardStyle: true

    readonly property var activePlayer: {
        const list = Mpris.players.values || [];
        let pausedCandidate = null;
        for (let i = 0; i < list.length; i++) {
            const p = list[i];
            if (!p)
                continue;
            const hasMeta = (p.trackTitle && p.trackTitle.trim().length > 0)
                         || (p.trackArtist && p.trackArtist.trim().length > 0);
            if (!hasMeta)
                continue;
            if (p.playbackState === MprisPlaybackState.Playing)
                return p;
            if (p.playbackState === MprisPlaybackState.Paused && !pausedCandidate)
                pausedCandidate = p;
        }
        return pausedCandidate;
    }

    readonly property bool isPlaying: activePlayer !== null && activePlayer.playbackState === MprisPlaybackState.Playing
    readonly property bool isPaused: activePlayer !== null && activePlayer.playbackState === MprisPlaybackState.Paused

    visible: activePlayer !== null

    function playerIcon(player) {
        if (!player)
            return "󰎈";
        const name = (player.desktopEntry || player.identity || "").toLowerCase().split(".")[0];
        if (name.includes("chrom"))
            return "";
        if (name.includes("firefox"))
            return "";
        if (name.includes("spotify"))
            return "";
        if (name.includes("elisa"))
            return "󰝚";
        if (name.includes("mpv"))
            return "";
        if (name.includes("vlc"))
            return "󰕼";
        return "󰎈";
    }

    // 按显示宽度截断（ASCII 计 1，非 ASCII 如中日韩计 2）
    function truncateWidth(str, maxW) {
        if (!str)
            return "";
        const clean = str.replace(/[\r\n]+/g, " ").trim();
        let out = "";
        let w = 0;
        for (let i = 0; i < clean.length; i++) {
            const code = clean.charCodeAt(i);
            const cw = code < 128 ? 1 : 2;
            if (w + cw > maxW)
                return out + "…";
            out += clean[i];
            w += cw;
        }
        return out;
    }

    readonly property string displayLine: {
        if (!activePlayer)
            return "";
        const title = truncateWidth(activePlayer.trackTitle || "", 28);
        const artist = truncateWidth(activePlayer.trackArtist || "", 18);
        let body = "";
        if (title.length > 0 && artist.length > 0)
            body = title + " - " + artist;
        else
            body = title.length > 0 ? title : artist;

        const icon = isPaused ? "󰏤" : playerIcon(activePlayer);
        return icon + "  " + body;
    }

    tooltipText: {
        if (!activePlayer)
            return "";
        const st = isPlaying ? "playing" : "paused";
        let lines = [(activePlayer.identity || "Player") + " (" + st + ")"];
        if (activePlayer.trackTitle)
            lines.push(activePlayer.trackTitle);
        if (activePlayer.trackArtist)
            lines.push(activePlayer.trackArtist);
        if (activePlayer.trackAlbum)
            lines.push(activePlayer.trackAlbum);
        lines.push("LMB: Play/Pause · RMB: Next · MMB: Prev");
        return lines.join("\n");
    }

    Text {
        text: root.displayLine
        color: root.isPaused ? Theme.subtext : Theme.accentMauve
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        font.italic: root.isPaused
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (activePlayer && activePlayer.canTogglePlaying)
            activePlayer.togglePlaying();
    }
    onRightClicked: {
        if (activePlayer && activePlayer.canGoNext)
            activePlayer.next();
    }
    onMiddleClicked: {
        if (activePlayer && activePlayer.canGoPrevious)
            activePlayer.previous();
    }
    onWheelUp: {
        if (activePlayer && activePlayer.volumeSupported)
            activePlayer.volume = Math.min(1.0, activePlayer.volume + 0.05);
    }
    onWheelDown: {
        if (activePlayer && activePlayer.volumeSupported)
            activePlayer.volume = Math.max(0.0, activePlayer.volume - 0.05);
    }
}
