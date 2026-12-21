#!/usr/bin/env bash
# Removable USB device monitor & top-right fuzzel dropdown menu

ICON_USB="󰕓"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/waybar"
MENU_FILE="$STATE_DIR/fuzzel.menu"

mounted_usb() {
    lsblk -rno NAME,TRAN,MOUNTPOINT 2>/dev/null | awk '$2 == "usb" && $4 != "" {print $4}'
}

case "${1:-}" in
    --menu)
        mkdir -p "$STATE_DIR"
        if pgrep -x fuzzel >/dev/null 2>&1; then
            raw="$(cat "$MENU_FILE" 2>/dev/null || true)"
            current="${raw%%:*}"
            pkill -x fuzzel 2>/dev/null || true
            rm -f "$MENU_FILE"
            if [[ "$current" == "usb" ]]; then
                exit 0
            fi
            for _ in 1 2 3 4 5; do
                pgrep -x fuzzel >/dev/null 2>&1 || break
                sleep 0.02
            done
        fi

        mapfile -t mps < <(mounted_usb)
        if [ "${#mps[@]}" -eq 0 ]; then
            notify-send "USB" "No mounted USB devices" 2>/dev/null
            exit 0
        fi

        printf 'usb:%s\n' "$$" > "$MENU_FILE"
        trap '[[ "$(cat "$MENU_FILE" 2>/dev/null || true)" == "usb:$$" ]] && rm -f "$MENU_FILE"' EXIT

        if command -v fuzzel >/dev/null 2>&1; then
            chosen=$(printf '%s\n' "${mps[@]}" | fuzzel \
                --dmenu \
                --anchor=top-right \
                --x-margin=14 \
                --y-margin=10 \
                --width=32 \
                --hide-prompt \
                --minimal-lines)
        elif command -v rofi >/dev/null 2>&1; then
            chosen=$(printf '%s\n' "${mps[@]}" | rofi -dmenu -p "Open USB Device")
        fi
        [ -n "${chosen:-}" ] && xdg-open "$chosen"
        exit 0
        ;;
esac

mapfile -t mps < <(mounted_usb)
if [ "${#mps[@]}" -eq 0 ]; then
    printf '{"text":"%s","class":"none","tooltip":"USB: No mounted devices"}\n' "$ICON_USB"
else
    count="${#mps[@]}"
    list=$(printf '%s\n' "${mps[@]}" | paste -sd',' - | sed 's/,/, /g')
    printf '{"text":"%s  %d","class":"present","tooltip":"USB: %d mounted (%s)\\nLeft-click: Open device menu"}\n' "$ICON_USB" "$count" "$count" "$list"
fi
