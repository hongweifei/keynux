#!/bin/sh
# 校验机型描述字段、设备树与面板固件的一致性。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/image/device-profile.sh"
DEVICE_DIR=$ROOT/data/devices
PANEL_DIR=$ROOT/packages/keynux-panel-firmware
DTB_DIR=$ROOT/packages/linux-keynux
PASS=0

fail() {
	printf '失败：%s\n' "$*" >&2
	exit 1
}

ok() {
	PASS=$((PASS + 1))
}

for expected in rg35xx-h rg35xx-plus rg35xx-sp rg35xx-2024; do
	profile=$DEVICE_DIR/$expected.conf
	[ -f "$profile" ] || fail "缺少 $profile"
	[ "$(profile_value "$profile" id)" = "$expected" ] || fail "$expected id 不一致"
	[ -n "$(profile_value "$profile" name)" ] || fail "$expected 缺少 name"
	[ "$(profile_value "$profile" width)" = "640" ] || fail "$expected 宽度"
	[ "$(profile_value "$profile" height)" = "480" ] || fail "$expected 高度"
	[ -n "$(profile_value "$profile" match)" ] || fail "$expected 缺少 match"
	ok

	match=$(profile_value "$profile" match)
	case "$match" in
		*"$expected"*) ok ;;
		*) fail "$expected 的 match 未包含自身" ;;
	esac

	dtb=$(profile_value "$profile" dtb)
	dts=${dtb%.dtb}.dts
	[ -f "$DTB_DIR/$dts" ] || fail "$expected 设备树源不存在：$dts"
	ok
	dtb_rev6=$(profile_value "$profile" dtb_rev6)
	dts=${dtb_rev6%.dtb}.dts
	[ -f "$DTB_DIR/$dts" ] || fail "$expected rev6 设备树源不存在：$dts"
	ok

	panel=$(profile_value "$profile" panel)
	[ -f "$PANEL_DIR/$panel.panel" ] || fail "$expected 面板固件不存在：$panel"
	ok
done

[ "$(profile_value "$DEVICE_DIR/rg35xx-h.conf" has_stick)" = "true" ] ||
	fail "RG35XX H 应标记摇杆"
for model in rg35xx-plus rg35xx-sp rg35xx-2024; do
	[ "$(profile_value "$DEVICE_DIR/$model.conf" has_stick)" = "false" ] ||
		fail "$model 不应标记摇杆"
done
ok

ids=$(for profile in "$DEVICE_DIR"/*.conf; do profile_value "$profile" id; done)
count=$(printf '%s\n' "$ids" | sort -u | wc -l)
[ "$count" -eq 4 ] || fail "机型 id 不唯一"
ok

printf '通过 %d 项\n' "$PASS"
