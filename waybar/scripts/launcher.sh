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

if [[ -x "$CAT_SCRIPT" && -f "$LAUNCHER_THEME" ]]; then
    if mapfile -t rofi_cfg < <("$CAT_SCRIPT" --modes) && [[ "${#rofi_cfg[@]}" -ge 2 ]]; then
        exec rofi \
            -theme "$LAUNCHER_THEME" \
            -display-drun "${rofi_cfg[0]}" \
            -modes "${rofi_cfg[1]}" \
            -show drun
    fi
fi

exec rofi -show drun
