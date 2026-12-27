#!/usr/bin/env bash
# Waybar 自动隐藏控制脚本（支持右键空白处切换常驻 / 顶边悬停自动隐藏，并持久化状态）
# 用法：
#   autohide.sh --enable    开启自动隐藏（overlay 非独占 + 顶边 2px 悬停触发）
#   autohide.sh --disable   恢复常驻显示（关闭自动隐藏守护）
#   autohide.sh --toggle    切换状态
#   autohide.sh --restore   登录时按已保存状态恢复
#   autohide.sh --reload    保持当前模式重载 Waybar

set -euo pipefail

case ":${PATH:-}:" in
    *":$HOME/.local/bin:"*) ;;
    *) export PATH="$HOME/.local/bin:${PATH:-/usr/local/bin:/usr/bin:/bin}" ;;
esac

STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/waybar"
STATE_FILE="$STATE_DIR/autohide-enabled"
DAEMON_PID_FILE="$STATE_DIR/autohide.pid"
CONFIG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/waybar"
AUTOHIDE_CFG="$CONFIG_DIR/config-autohide.json"

mkdir -p "$STATE_DIR"

stop_daemon() {
    if [[ -f "$DAEMON_PID_FILE" ]]; then
        local pid
        pid="$(cat "$DAEMON_PID_FILE" 2>/dev/null || true)"
        if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
            kill "$pid" 2>/dev/null || true
        fi
        rm -f "$DAEMON_PID_FILE"
    fi
    pkill -x waybar-autohide 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        if ! pgrep -x waybar-autohide >/dev/null 2>&1; then
            break
        fi
        sleep 0.05
    done
}

stop_waybar() {
    if pgrep -x waybar >/dev/null 2>&1 || pgrep -x '.waybar-wrapped' >/dev/null 2>&1; then
        pkill -x waybar 2>/dev/null || true
        pkill -x '.waybar-wrapped' 2>/dev/null || true
        for _ in 1 2 3 4 5 6 7 8 9 10; do
            if ! pgrep -x waybar >/dev/null 2>&1 && ! pgrep -x '.waybar-wrapped' >/dev/null 2>&1; then
                break
            fi
            sleep 0.05
        done
    fi
}

ensure_tray_daemon() {
    if ! command -v waybar-tray-panel >/dev/null 2>&1; then
        return 0
    fi
    if ! pgrep -f '[w]aybar-tray-panel --daemon' >/dev/null 2>&1; then
        setsid -f waybar-tray-panel --daemon </dev/null >/dev/null 2>&1
        for _ in 1 2 3 4 5 6 7 8 9 10; do
            if pgrep -f '[w]aybar-tray-panel --daemon' >/dev/null 2>&1; then
                break
            fi
            sleep 0.03
        done
        sleep 0.08
    fi
}

ensure_workspaces_daemon() {
    if ! command -v waybar-workspaces-panel >/dev/null 2>&1; then
        return 0
    fi
    local proxy_sock
    proxy_sock="$(waybar-workspaces-panel --proxy-socket 2>/dev/null || true)"
    if ! pgrep -f '[w]aybar-workspaces-panel --daemon' >/dev/null 2>&1; then
        setsid -f waybar-workspaces-panel --daemon </dev/null >/dev/null 2>&1
        for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
            if [[ -n "$proxy_sock" && -S "$proxy_sock" ]]; then
                break
            fi
            sleep 0.04
        done
    fi
}

launch_waybar() {
    local proxy_sock=""
    if command -v waybar-workspaces-panel >/dev/null 2>&1; then
        proxy_sock="$(waybar-workspaces-panel --proxy-socket 2>/dev/null || true)"
    fi
    if [[ -n "$proxy_sock" && -S "$proxy_sock" ]]; then
        NIRI_SOCKET="$proxy_sock" setsid -f waybar "$@" </dev/null >/dev/null 2>&1
    else
        setsid -f waybar "$@" </dev/null >/dev/null 2>&1
    fi
}

start_autohide() {
    printf '1\n' > "$STATE_FILE"
    stop_daemon
    stop_waybar
    ensure_tray_daemon
    ensure_workspaces_daemon

    if [[ -f "$AUTOHIDE_CFG" ]]; then
        launch_waybar -c "$AUTOHIDE_CFG"
    else
        launch_waybar
    fi

    for _ in $(seq 1 20); do
        if pgrep -x '.waybar-wrapped' >/dev/null 2>&1 || pgrep -x waybar >/dev/null 2>&1; then
            break
        fi
        sleep 0.05
    done
    sleep 0.1
    if command -v waybar-autohide >/dev/null 2>&1; then
        setsid -f waybar-autohide </dev/null >/dev/null 2>&1
    fi
}

start_pinned() {
    printf '0\n' > "$STATE_FILE"
    stop_daemon
    stop_waybar
    ensure_tray_daemon
    ensure_workspaces_daemon
    launch_waybar
}

is_enabled() {
    [[ -f "$STATE_FILE" ]] && [[ "$(cat "$STATE_FILE" 2>/dev/null || true)" == "1" ]]
}

case "${1:---toggle}" in
    --enable|enable)
        start_autohide
        ;;
    --disable|disable)
        start_pinned
        ;;
    --toggle|toggle)
        if is_enabled; then
            start_pinned
        else
            start_autohide
        fi
        ;;
    --restore|restore)
        if is_enabled; then
            start_autohide
        fi
        ;;
    --reload|reload)
        if is_enabled; then
            start_autohide
        else
            start_pinned
        fi
        ;;
    *)
        printf 'Usage: %s [--enable|--disable|--toggle|--restore|--reload]\n' "$0" >&2
        exit 1
        ;;
esac
