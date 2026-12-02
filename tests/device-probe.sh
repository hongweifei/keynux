#!/bin/sh
# 采集 H700 真机事实，用于测试报告与缺陷记录。只读，不修改系统。
# 用法：在合成器会话内执行 sh tests/device-probe.sh > /tmp/keynux-device.txt
set -u

section() { printf '\n== %s ==\n' "$1"; }
show() {
  if [ -r "$1" ]; then
    cat "$1"
  else
    printf '(不可读: %s)\n' "$1"
  fi
}

section "机型"
show /proc/device-tree/model
printf '\n'
if [ -r /proc/device-tree/compatible ]; then
  tr '\0' '\n' < /proc/device-tree/compatible
fi

section "内核"
uname -a
show /proc/cmdline

section "显示"
ls -l /sys/class/drm 2>/dev/null || true
for status in /sys/class/drm/card*-*/status; do
  [ -r "$status" ] || continue
  printf '%s: %s\n' "$status" "$(cat "$status")"
done
if command -v modetest >/dev/null 2>&1; then
  modetest -c 2>/dev/null | head -n 80
else
  printf '(未安装 modetest)\n'
fi

section "背光"
for dir in /sys/class/backlight/*; do
  [ -d "$dir" ] || continue
  printf '%s: brightness=%s max=%s\n' "$dir" \
    "$(cat "$dir/brightness" 2>/dev/null)" \
    "$(cat "$dir/max_brightness" 2>/dev/null)"
done

section "输入设备"
if [ -r /proc/bus/input/devices ]; then
  grep -E '^(N|H|P):' /proc/bus/input/devices
else
  printf '(不可读: /proc/bus/input/devices)\n'
fi

section "电源与温度"
for dir in /sys/class/power_supply/*; do
  [ -d "$dir" ] || continue
  printf '%s: type=%s status=%s capacity=%s online=%s\n' "$dir" \
    "$(cat "$dir/type" 2>/dev/null)" \
    "$(cat "$dir/status" 2>/dev/null)" \
    "$(cat "$dir/capacity" 2>/dev/null)" \
    "$(cat "$dir/online" 2>/dev/null)"
  printf '  energy_now=%s power_now=%s voltage_now=%s\n' \
    "$(cat "$dir/energy_now" 2>/dev/null)" \
    "$(cat "$dir/power_now" 2>/dev/null)" \
    "$(cat "$dir/voltage_now" 2>/dev/null)"
done
for zone in /sys/class/thermal/thermal_zone*; do
  [ -d "$zone" ] || continue
  printf '%s: %s\n' "$zone" "$(cat "$zone/temp" 2>/dev/null)"
done

section "渲染与显示驱动"
if command -v dmesg >/dev/null 2>&1; then
  dmesg 2>/dev/null | grep -iE 'panfrost|mali|sun4i-drm|sun8i|tcon_lcd|tcon-top|nv3052' | tail -n 40
fi

section "Keynux 会话"
if command -v keynuxctl >/dev/null 2>&1; then
  keynuxctl state 2>&1 || true
else
  printf '(未安装 keynuxctl)\n'
fi

section "合成器日志"
if command -v journalctl >/dev/null 2>&1; then
  journalctl -u keynux -n 40 --no-pager 2>&1 || true
fi
