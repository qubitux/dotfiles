#!/usr/bin/env bash
# Waybar custom/mpris 监控脚本：
# - 解决 Waybar v0.16.0 原生 mpris 模块在播放器转为 Stopped（如关闭 Chrome 视频标签页）时
#   跳过刷新、界面停留在上一帧播放状态的问题；
# - 仅在存在 Playing / Paused 播放器且有有效元数据时显示，Stopped 或无播放器时输出空文本自动隐藏；
# - 同时监听 playerctl status 与 metadata 事件流，实时响应播放/暂停/停止/切歌/播放器上下线。

set -uo pipefail
shopt -u patsub_replacement 2>/dev/null || true

TITLE_MAX=28
ARTIST_MAX=18
SEP=$'\x1f'

if ! command -v playerctl >/dev/null 2>&1; then
    printf '{"text":"","class":"empty","tooltip":""}\n'
    exit 0
fi

player_icon() {
    local name="${1,,}"
    name="${name%%.*}"
    case "$name" in
        chromium|chrome|google-chrome) printf '%s' "" ;;
        firefox)                       printf '%s' "" ;;
        spotify)                       printf '%s' "" ;;
        elisa)                         printf '%s' "󰝚" ;;
        mpv)                           printf '%s' "" ;;
        vlc)                           printf '%s' "󰕼" ;;
        *)                             printf '%s' "󰎈" ;;
    esac
}

# 按显示宽度截断（ASCII 计 1 宽，非 ASCII 如中日韩字符计 2 宽）
truncate_width() {
    local str="$1"
    local max_w="$2"
    local out=""
    local w=0
    local i ch ord cw
    local len="${#str}"

    for (( i = 0; i < len; i++ )); do
        ch="${str:i:1}"
        printf -v ord '%d' "'$ch"
        if (( ord >= 0 && ord < 128 )); then
            cw=1
        else
            cw=2
        fi
        if (( w + cw > max_w )); then
            printf '%s…' "$out"
            return
        fi
        out+="$ch"
        (( w += cw ))
    done
    printf '%s' "$out"
}

pango_escape() {
    local s="$1"
    s="${s//&/&amp;}"
    s="${s//</&lt;}"
    s="${s//>/&gt;}"
    printf '%s' "$s"
}

json_escape() {
    local s="$1"
    s="${s//\\/\\\\}"
    s="${s//\"/\\\"}"
    s="${s//$'\r'/}"
    s="${s//$'\n'/\\n}"
    s="${s//$'\t'/ }"
    printf '%s' "$s"
}

sanitize_field() {
    local s="$1"
    s="${s//$'\r'/}"
    s="${s//$'\n'/ }"
    printf '%s' "$s"
}

LAST_JSON=""

emit_json() {
    local payload="$1"
    if [[ "$payload" != "$LAST_JSON" ]]; then
        printf '%s\n' "$payload"
        LAST_JSON="$payload"
    fi
}

render_current() {
    local best_player="" best_status="" best_title="" best_artist="" best_album=""
    local line p st ti ar al

    while IFS= read -r line; do
        [[ -z "$line" ]] && continue
        IFS="$SEP" read -r p st ti ar al <<< "$line"
        ti="$(sanitize_field "${ti:-}")"
        ar="$(sanitize_field "${ar:-}")"
        al="$(sanitize_field "${al:-}")"

        # 仅保留 Playing / Paused；忽略 Stopped 及完全无曲目信息的空壳实例
        case "$st" in
            Playing)
                if [[ -n "$ti" || -n "$ar" ]]; then
                    best_player="$p"
                    best_status="$st"
                    best_title="$ti"
                    best_artist="$ar"
                    best_album="$al"
                    break
                fi
                ;;
            Paused)
                if [[ -z "$best_status" && ( -n "$ti" || -n "$ar" ) ]]; then
                    best_player="$p"
                    best_status="$st"
                    best_title="$ti"
                    best_artist="$ar"
                    best_album="$al"
                fi
                ;;
        esac
    done < <(playerctl -a metadata --format "{{playerName}}${SEP}{{status}}${SEP}{{title}}${SEP}{{artist}}${SEP}{{album}}" 2>/dev/null || true)

    if [[ -z "$best_status" ]]; then
        emit_json '{"text":"","class":"empty","tooltip":""}'
        return
    fi

    local t_short a_short dynamic=""
    t_short="$(truncate_width "$best_title" "$TITLE_MAX")"
    a_short="$(truncate_width "$best_artist" "$ARTIST_MAX")"

    if [[ -n "$t_short" && -n "$a_short" ]]; then
        dynamic="$(pango_escape "$t_short") - $(pango_escape "$a_short")"
    elif [[ -n "$t_short" ]]; then
        dynamic="$(pango_escape "$t_short")"
    else
        dynamic="$(pango_escape "$a_short")"
    fi

    local text css_class
    if [[ "$best_status" == "Paused" ]]; then
        text="󰏤  <i>${dynamic}</i>"
        css_class="paused"
    else
        local icon
        icon="$(player_icon "$best_player")"
        text="${icon}  ${dynamic}"
        css_class="playing"
    fi

    local status_lower="${best_status,,}"
    local tooltip="${best_player} (${status_lower})"
    [[ -n "$best_title" ]]  && tooltip+=$'\n'"$best_title"
    [[ -n "$best_artist" ]] && tooltip+=$'\n'"$best_artist"
    [[ -n "$best_album" ]]  && tooltip+=$'\n'"$best_album"
    tooltip="$(pango_escape "$tooltip")"

    emit_json "{\"text\":\"$(json_escape "$text")\",\"class\":\"${css_class}\",\"tooltip\":\"$(json_escape "$tooltip")\"}"
}

# 支持单次测试模式（--once）
if [[ "${1:-}" == "--once" ]]; then
    render_current
    exit 0
fi

FIFO_DIR="$(mktemp -d "${XDG_RUNTIME_DIR:-/tmp}/waybar-mpris.XXXXXX")"
FIFO="${FIFO_DIR}/events"
mkfifo "$FIFO"

PIDS=()
cleanup() {
    local pid
    for pid in "${PIDS[@]}"; do
        kill "$pid" 2>/dev/null || true
    done
    rm -rf "$FIFO_DIR"
}
trap cleanup EXIT INT TERM

# 启动双事件流监听（status 捕获播放/暂停/停止/上下线；metadata 捕获切歌与标题更新）
(
    child=""
    trap '[[ -n "$child" ]] && kill "$child" 2>/dev/null || true; exit 0' EXIT INT TERM
    while true; do
        playerctl -a -F status --format 'S' 2>/dev/null &
        child="$!"
        wait "$child" 2>/dev/null || true
        child=""
        sleep 1
    done
) > "$FIFO" &
PIDS+=("$!")

(
    child=""
    trap '[[ -n "$child" ]] && kill "$child" 2>/dev/null || true; exit 0' EXIT INT TERM
    while true; do
        playerctl -a -F metadata --format 'M' 2>/dev/null &
        child="$!"
        wait "$child" 2>/dev/null || true
        child=""
        sleep 1
    done
) > "$FIFO" &
PIDS+=("$!")

# 首次渲染当前状态
render_current

# 事件驱动刷新（防抖：短时间突发事件合并为一次查询）
while IFS= read -r _; do
    while IFS= read -r -t 0.05 _; do :; done
    render_current
done < "$FIFO"
