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

for profile in "$DEVICE_DIR"/*.conf; do
	[ -f "$profile" ] || fail "缺少机型描述"
	id=$(profile_value "$profile" id)
	expected=${profile##*/}
	expected=${expected%.conf}
	[ "$id" = "$expected" ] || fail "$expected 的 id 与文件名不一致"
	ok

	for field in name match soc vendor aliases dtb panel width height; do
		[ -n "$(profile_value "$profile" "$field" || true)" ] ||
			fail "$expected 缺少 $field"
	done
	ok

	width=$(profile_value "$profile" width)
	height=$(profile_value "$profile" height)
	case "$width" in
		'' | *[!0-9]*) fail "$expected 的 width 不是整数" ;;
	esac
	case "$height" in
		'' | *[!0-9]*) fail "$expected 的 height 不是整数" ;;
	esac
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

	dtb_rev6=$(profile_value "$profile" dtb_rev6) || dtb_rev6=
	if [ -n "$dtb_rev6" ]; then
		dts=${dtb_rev6%.dtb}.dts
		[ -f "$DTB_DIR/$dts" ] || fail "$expected rev6 设备树源不存在：$dts"
		ok
	fi

	aliases=$(profile_value "$profile" aliases)
	for alias in $aliases; do
		case "$alias" in
			*.dtb) ok ;;
			*) fail "$expected 的别名不是 dtb：$alias" ;;
		esac
	done

	panel=$(profile_value "$profile" panel)
	[ -f "$PANEL_DIR/$panel.panel" ] || fail "$expected 面板固件不存在：$panel"
	ok
done

if [ -f "$DEVICE_DIR/rg35xx-h.conf" ]; then
	[ "$(profile_value "$DEVICE_DIR/rg35xx-h.conf" has_stick)" = "true" ] ||
		fail "RG35XX H 应标记摇杆"
	for model in rg35xx-plus rg35xx-sp rg35xx-2024; do
		[ ! -f "$DEVICE_DIR/$model.conf" ] ||
			[ "$(profile_value "$DEVICE_DIR/$model.conf" has_stick)" = "false" ] ||
			fail "$model 不应标记摇杆"
	done
	ok
fi

ids=$(for profile in "$DEVICE_DIR"/*.conf; do profile_value "$profile" id; done)
count=$(printf '%s\n' "$ids" | sort -u | wc -l)
total=$(printf '%s\n' "$ids" | wc -l)
[ "$count" -eq "$total" ] || fail "机型 id 不唯一"
ok

printf '通过 %d 项\n' "$PASS"
