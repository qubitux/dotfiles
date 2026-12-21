#!/usr/bin/env bash
# 蓝牙状态显示 / 开关
# 左键切换开关，右键打开 blueman-manager

ICON_OFF="󰂲"
ICON_ON="󰂯"
ICON_CONNECTED="󰂱"

toggle() {
    if bluetoothctl show | grep -q "Powered: yes"; then
        bluetoothctl power off
    else
        bluetoothctl power on
    fi
}

case "$1" in
    --toggle)
        toggle
        exit 0
        ;;
esac

if ! command -v bluetoothctl >/dev/null 2>&1; then
    printf '{"text":"%s","class":"disabled","tooltip":"Bluetooth: bluez not installed"}\n' "$ICON_OFF"
    exit 0
fi

if ! bluetoothctl show | grep -q "Powered: yes"; then
    printf '{"text":"%s","class":"off","tooltip":"Bluetooth: Off\\nLeft-click: Power on\\nRight-click: Manager"}\n' "$ICON_OFF"
    exit 0
fi

connected=$(bluetoothctl devices Connected | cut -d' ' -f3- | paste -sd',' - | sed 's/,/, /g')
if [ -n "$connected" ]; then
    printf '{"text":"%s","class":"connected","tooltip":"Bluetooth: Connected (%s)\\nLeft-click: Power off\\nRight-click: Manager"}\n' "$ICON_CONNECTED" "$connected"
else
    printf '{"text":"%s","class":"on","tooltip":"Bluetooth: On (No devices connected)\\nLeft-click: Power off\\nRight-click: Manager"}\n' "$ICON_ON"
fi
