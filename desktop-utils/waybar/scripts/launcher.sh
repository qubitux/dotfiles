#!/usr/bin/env bash
# Waybar top-left application launcher using native Wayland rofi (v2.1+)
# Supports smooth mouse-wheel scrolling, scrollbar, click-outside-to-exit, and strict single-instance toggle

set -euo pipefail

# 若已有 rofi 实例在运行（兼容 NixOS wrapper 的 .rofi-wrapped 进程名），直接关闭收起
if pgrep -x rofi >/dev/null 2>&1 || pgrep -x '.rofi-wrapped' >/dev/null 2>&1; then
    pkill -x rofi 2>/dev/null || true
    pkill -x '.rofi-wrapped' 2>/dev/null || true
    exit 0
fi

# 若当前打开着 fuzzel（如 USB 菜单），先关闭避免双弹窗叠加
if pgrep -x fuzzel >/dev/null 2>&1; then
    pkill -x fuzzel 2>/dev/null || true
fi

CAT_SCRIPT="${XDG_CONFIG_HOME:-$HOME/.config}/rofi/scripts/rofi-apps-cat"
LAUNCHER_THEME="${XDG_CONFIG_HOME:-$HOME/.config}/rofi/launcher.rasi"

fallback_reason=""
if [[ ! -x "$CAT_SCRIPT" ]]; then
    fallback_reason="未找到可执行脚本: $CAT_SCRIPT"
elif [[ ! -f "$LAUNCHER_THEME" ]]; then
    fallback_reason="未找到分类主题: $LAUNCHER_THEME"
else
    err_file=$(mktemp)
    trap 'rm -f "$err_file"' EXIT
    if rofi_out=$("$CAT_SCRIPT" --modes 2>"$err_file"); then
        mapfile -t rofi_cfg <<< "$rofi_out"
        if [[ "${#rofi_cfg[@]}" -ge 2 ]]; then
            rm -f "$err_file"
            trap - EXIT
            exec rofi \
                -theme "$LAUNCHER_THEME" \
                -display-drun "${rofi_cfg[0]}" \
                -modes "${rofi_cfg[1]}" \
                -show drun
        fi
        fallback_reason="分类脚本输出格式异常"
    else
        fallback_reason=$(tr '\n' ' ' < "$err_file" | sed 's/[[:space:]]*$//')
        fallback_reason="${fallback_reason:-分类脚本执行失败}"
    fi
    rm -f "$err_file"
    trap - EXIT
fi

printf 'launcher.sh: %s; falling back to plain drun\n' "$fallback_reason" >&2
if command -v notify-send >/dev/null 2>&1; then
    notify-send -u normal -a "Rofi Launcher" \
        "Rofi 分类菜单未启用（已回退普通模式）" \
        "$fallback_reason" >/dev/null 2>&1 || true
fi

exec rofi -show drun
