#!/usr/bin/env bash
# Waybar 昼夜交替主题切换脚本
# 复用 ~/.config/gammastep/config.ini 的经纬度计算日出日落，支持自动同步与手动一键切换。
# 用法：
#   theme.sh [--status]   输出 Waybar custom/theme JSON 状态（默认）
#   theme.sh --sync       按日出日落同步（保留当前周期内的手动覆盖，下一自然周期自动恢复）
#   theme.sh --toggle     手动一键切换白天/夜晚（并在当前自然周期内保持覆盖）
#   theme.sh --auto       清除手动覆盖并立即按日出日落同步
#   theme.sh --day        手动切换为白天（Catppuccin Latte）
#   theme.sh --night      手动切换为夜晚（Catppuccin Mocha）

set -euo pipefail

STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/waybar"
ACTIVE_CSS="$STATE_DIR/theme.css"
ACTIVE_FUZZEL="$STATE_DIR/fuzzel-theme.ini"
ACTIVE_ROFI="$STATE_DIR/rofi-theme.rasi"
STATE_FILE="$STATE_DIR/theme-state"
THEMES_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/waybar/themes"
GAMMASTEP_CFG="${XDG_CONFIG_HOME:-$HOME/.config}/gammastep/config.ini"

mkdir -p "$STATE_DIR"

# 根据 gammastep -p 检测当前自然昼夜（day / night）
detect_natural_period() {
    if command -v gammastep >/dev/null 2>&1 && [[ -f "$GAMMASTEP_CFG" ]]; then
        local out period temp
        if out="$(gammastep -p -c "$GAMMASTEP_CFG" 2>&1)"; then
            period="$(printf '%s\n' "$out" | awk -F': ' '/Period:/ {print $2; exit}')"
            case "$period" in
                Daytime)
                    printf 'day\n'
                    return 0
                    ;;
                Night)
                    printf 'night\n'
                    return 0
                    ;;
                Transition)
                    temp="$(printf '%s\n' "$out" | awk -F': ' '/Color temperature:/ {gsub(/K/, "", $2); print $2; exit}')"
                    if [[ -n "$temp" ]] && (( temp >= 5350 )); then
                        printf 'day\n'
                    else
                        printf 'night\n'
                    fi
                    return 0
                    ;;
            esac
        fi
    fi

    # 兜底：当 gammastep 不可用时按固定时间段（07:00-19:00 为白天）
    local hour
    hour="$(date +%-H)"
    if (( hour >= 7 && hour < 19 )); then
        printf 'day\n'
    else
        printf 'night\n'
    fi
}

read_state() {
    MODE="auto"
    THEME=""
    OVERRIDE_PERIOD="none"

    if [[ -f "$STATE_FILE" ]]; then
        local key val
        while IFS='=' read -r key val; do
            case "$key" in
                MODE) MODE="$val" ;;
                THEME) THEME="$val" ;;
                OVERRIDE_PERIOD) OVERRIDE_PERIOD="$val" ;;
            esac
        done < "$STATE_FILE"
    fi
}

write_state() {
    local mode="$1"
    local theme="$2"
    local override_period="$3"
    cat > "$STATE_FILE" <<EOF
MODE=$mode
THEME=$theme
OVERRIDE_PERIOD=$override_period
EOF
}

apply_theme() {
    local target="$1"
    local notify="${2:-1}"
    local src="$THEMES_DIR/${target}.css"
    local fuzzel_src="$THEMES_DIR/fuzzel-${target}.ini"
    local rofi_src="$THEMES_DIR/rofi-${target}.rasi"

    if [[ ! -f "$src" ]]; then
        printf 'Error: theme file not found: %s\n' "$src" >&2
        return 1
    fi

    local changed=0
    if [[ ! -f "$ACTIVE_CSS" ]] || ! cmp -s "$src" "$ACTIVE_CSS"; then
        # 确保文件可写且原地覆写保持 inode 不变
        [[ -f "$ACTIVE_CSS" ]] && chmod u+w "$ACTIVE_CSS" 2>/dev/null || true
        cat "$src" > "$ACTIVE_CSS"
        changed=1
    fi

    if [[ -f "$fuzzel_src" ]]; then
        if [[ ! -f "$ACTIVE_FUZZEL" ]] || ! cmp -s "$fuzzel_src" "$ACTIVE_FUZZEL"; then
            [[ -f "$ACTIVE_FUZZEL" ]] && chmod u+w "$ACTIVE_FUZZEL" 2>/dev/null || true
            cat "$fuzzel_src" > "$ACTIVE_FUZZEL"
        fi
    fi

    if [[ -f "$rofi_src" ]]; then
        if [[ ! -f "$ACTIVE_ROFI" ]] || ! cmp -s "$rofi_src" "$ACTIVE_ROFI"; then
            [[ -f "$ACTIVE_ROFI" ]] && chmod u+w "$ACTIVE_ROFI" 2>/dev/null || true
            cat "$rofi_src" > "$ACTIVE_ROFI"
        fi
    fi

    if [[ "$notify" == "1" ]] && command -v pkill >/dev/null 2>&1; then
        local autohide_on=0
        if [[ -f "$STATE_DIR/autohide-enabled" ]] && [[ "$(cat "$STATE_DIR/autohide-enabled" 2>/dev/null || true)" == "1" ]]; then
            autohide_on=1
        fi

        if [[ "$changed" == "1" && "$autohide_on" == "0" ]]; then
            # 主动向 Waybar 发送 SIGUSR2 实时重载 CSS 与配置（自动隐藏态依赖 reload_style_on_change 静默重载，避免触发 SIGUSR2=hide）
            pkill -SIGUSR2 -x '.waybar-wrapped' 2>/dev/null || pkill -SIGUSR2 -x waybar 2>/dev/null || true
        else
            # 刷新 custom/theme 图标
            pkill -RTMIN+8 -x '.waybar-wrapped' 2>/dev/null || pkill -RTMIN+8 -x waybar 2>/dev/null || true
        fi
    fi

    return 0
}

sync_theme() {
    local notify="${1:-1}"
    local natural
    natural="$(detect_natural_period)"
    read_state

    if [[ "$MODE" == "manual" && "$OVERRIDE_PERIOD" == "$natural" && ( "$THEME" == "day" || "$THEME" == "night" ) ]]; then
        # 仍处于同一自然周期内，保留用户的手动覆盖
        apply_theme "$THEME" "$notify"
    else
        # 自动模式，或自然昼夜已进入下一周期，恢复自动跟随
        MODE="auto"
        THEME="$natural"
        OVERRIDE_PERIOD="none"
        write_state "$MODE" "$THEME" "$OVERRIDE_PERIOD"
        apply_theme "$THEME" "$notify"
    fi
}

set_manual_theme() {
    local target="$1"
    local natural
    natural="$(detect_natural_period)"

    if [[ "$target" == "$natural" ]]; then
        # 切回与自然周期一致时直接恢复自动状态
        write_state "auto" "$target" "none"
    else
        write_state "manual" "$target" "$natural"
    fi
    apply_theme "$target" 1
}

toggle_theme() {
    read_state
    local current="$THEME"
    if [[ "$current" != "day" && "$current" != "night" ]]; then
        current="$(detect_natural_period)"
    fi

    if [[ "$current" == "day" ]]; then
        set_manual_theme "night"
    else
        set_manual_theme "day"
    fi
}

print_status() {
    sync_theme 0
    read_state

    local icon label mode_desc
    if [[ "$THEME" == "day" ]]; then
        icon="󰖨"
        label="Theme: Day (Catppuccin Latte)"
    else
        icon="󰖔"
        label="Theme: Night (Catppuccin Mocha)"
    fi

    if [[ "$MODE" == "manual" ]]; then
        mode_desc="Manual (resets next sunrise/sunset)"
    else
        mode_desc="Auto (gammastep sunrise/sunset)"
    fi

    printf '{"text":"%s","tooltip":"%s\\nMode: %s\\nLeft-click: Toggle day/night\\nRight-click: Reset to auto","class":"%s"}\n' \
        "$icon" "$label" "$mode_desc" "$THEME"
}

case "${1:---status}" in
    --status|status)
        print_status
        ;;
    --sync|sync)
        sync_theme 1
        ;;
    --toggle|toggle)
        toggle_theme
        ;;
    --auto|auto)
        write_state "auto" "" "none"
        sync_theme 1
        ;;
    --day|day)
        set_manual_theme "day"
        ;;
    --night|night)
        set_manual_theme "night"
        ;;
    *)
        printf '用法: %s [--status|--sync|--toggle|--auto|--day|--night]\n' "$0" >&2
        exit 1
        ;;
esac
