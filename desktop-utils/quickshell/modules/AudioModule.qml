import QtQuick
import Quickshell.Services.Pipewire
import "../theme"
import "../components"

// 音频控制模块（基于原生 PipeWire 服务：左键静音切换，滚轮 +/-1% 音量，上限 100%）
BarPill {
    id: root

    readonly property var sink: Pipewire.defaultAudioSink

    PwObjectTracker {
        objects: root.sink ? [root.sink] : []
    }

    readonly property bool hasAudio: sink !== null && sink.audio !== null
    readonly property bool isMuted: hasAudio ? Boolean(sink.audio.muted) : false
    readonly property int volumePct: hasAudio ? Math.round(Math.max(0, sink.audio.volume) * 100) : 0
    readonly property string sinkDesc: {
        if (!sink)
            return "No Audio Sink";
        if (sink.nickname && sink.nickname.length > 0)
            return sink.nickname;
        if (sink.description && sink.description.length > 0)
            return sink.description;
        return sink.name || "Audio Output";
    }

    readonly property bool isHeadphone: {
        const s = (sinkDesc + " " + (sink ? sink.name : "")).toLowerCase();
        return s.includes("headphone") || s.includes("headset") || s.includes("earbud") || s.includes("airpod");
    }

    readonly property string iconGlyph: {
        if (isMuted)
            return "󰝟";
        if (isHeadphone)
            return "󰋋";
        if (volumePct <= 33)
            return "󰕿";
        if (volumePct <= 66)
            return "󰖀";
        return "󰕾";
    }

    tooltipText: sinkDesc + " (" + (isMuted ? "Muted" : (volumePct + "%")) + ")\nLMB: Toggle Mute · Scroll: ±1%"

    Text {
        text: root.isMuted ? "󰝟  Muted" : (root.iconGlyph + "  " + root.volumePct + "%")
        color: root.isMuted ? Theme.subtext : Theme.accentTeal
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSize
        verticalAlignment: Text.AlignVCenter
    }

    onClicked: {
        if (hasAudio)
            sink.audio.muted = !sink.audio.muted;
    }

    onWheelUp: {
        if (hasAudio) {
            if (sink.audio.muted)
                sink.audio.muted = false;
            sink.audio.volume = Math.min(1.0, sink.audio.volume + 0.01);
        }
    }

    onWheelDown: {
        if (hasAudio)
            sink.audio.volume = Math.max(0.0, sink.audio.volume - 0.01);
    }
}
