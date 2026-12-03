#!/bin/sh
# 校验平台描述、机型描述、设备树与面板固件的一致性。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/image/device-profile.sh"
PLATFORM_DIR=$ROOT/data/platforms
DEVICE_DIR=$ROOT/data/devices
KEYNUX_PLATFORM_DIR=$PLATFORM_DIR
PASS=0

fail() {
	printf '失败：%s\n' "$*" >&2
	exit 1
}

ok() {
	PASS=$((PASS + 1))
}

valid_id() {
	case "$1" in
		'' | . | .. | *[!A-Za-z0-9._-]*) return 1 ;;
	esac
}

platform_file() {
	printf '%s/%s.conf\n' "$PLATFORM_DIR" "$1"
}

[ -d "$PLATFORM_DIR" ] || fail "缺少平台描述目录"
for platform in "$PLATFORM_DIR"/*.conf; do
	[ -f "$platform" ] || fail "缺少平台描述"
	id=$(platform_value "$platform" id)
	name=${platform##*/}
	name=${name%.conf}
	[ "$id" = "$name" ] || fail "$name 的 id 与文件名不一致"
	valid_id "$id" || fail "$name 的 id 非法"
	ok

	for field in name arch soc dtb_vendor rootfs_url kernel_packages kernel_package \
		kernel_fallback_package kernel_source_dir panel_package panel_source_dir \
		uboot_package uboot_source_dir boot_offset_mib boot_size_mib boot_label \
		root_label boot_console uboot_seek_kib; do
		[ -n "$(platform_value "$platform" "$field" || true)" ] ||
			fail "$name 缺少 $field"
	done
	ok

	for field in boot_offset_mib boot_size_mib uboot_seek_kib; do
		value=$(platform_value "$platform" "$field")
		case "$value" in
			*[!0-9]*) fail "$name 的 $field 不是整数" ;;
		esac
	done
	offset=$(platform_value "$platform" boot_offset_mib)
	[ "$offset" -gt 0 ] || fail "$name 的 boot_offset_mib 必须大于 0"
	ok

	for field in boot_label root_label; do
		value=$(platform_value "$platform" "$field")
		case "$value" in
			'' | *[!A-Z0-9_]*) fail "$name 的 $field 不是 FAT 卷标" ;;
		esac
		[ "${#value}" -le 11 ] || fail "$name 的 $field 超过 11 个字符"
	done
	ok

	kernel_dir=$(platform_value "$platform" kernel_source_dir)
	panel_dir=$(platform_value "$platform" panel_source_dir)
	uboot_dir=$(platform_value "$platform" uboot_source_dir)
	[ -d "$ROOT/$kernel_dir" ] || fail "$name 的内核源码目录不存在：$kernel_dir"
	[ -d "$ROOT/$panel_dir" ] || fail "$name 的面板固件目录不存在：$panel_dir"
	[ -d "$ROOT/$uboot_dir" ] || fail "$name 的引导源码目录不存在：$uboot_dir"
	ok
done

for profile in "$DEVICE_DIR"/*.conf; do
	[ -f "$profile" ] || fail "缺少机型描述"
	id=$(profile_value "$profile" id)
	expected=${profile##*/}
	expected=${expected%.conf}
	[ "$id" = "$expected" ] || fail "$expected 的 id 与文件名不一致"
	ok

	for field in name platform match aliases dtb panel width height; do
		[ -n "$(profile_value "$profile" "$field" || true)" ] ||
			fail "$expected 缺少 $field"
	done
	ok

	for field in soc vendor; do
		[ -z "$(profile_value "$profile" "$field" || true)" ] ||
			fail "$expected 不应包含平台字段 $field"
	done
	ok

	platform=$(profile_platform "$profile")
	platform_ref=$(platform_file "$platform")
	[ -f "$platform_ref" ] || fail "$expected 引用了不存在的平台：$platform"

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

	kernel_dir=$(platform_value "$platform_ref" kernel_source_dir)
	panel_dir=$(platform_value "$platform_ref" panel_source_dir)
	vendor=$(profile_vendor "$profile")
	[ "$vendor" = "$(platform_value "$platform_ref" dtb_vendor)" ] ||
		fail "$expected 的厂商目录未从平台继承"
	ok

	dtb=$(profile_value "$profile" dtb)
	dtb_rev6=$(profile_value "$profile" dtb_rev6) || dtb_rev6=
	if [ -n "$dtb_rev6" ] && [ "$dtb" != "$dtb_rev6" ]; then
		# 基础设备树来自内核源码，仓库内只保存 rev6 面板覆盖层。
		dts=${dtb_rev6%.dtb}.dts
		[ -f "$ROOT/$kernel_dir/$dts" ] ||
			fail "$expected rev6 设备树源不存在：$dts"
		ok
	else
		dts=${dtb%.dtb}.dts
		[ -f "$ROOT/$kernel_dir/$dts" ] || fail "$expected 设备树源不存在：$dts"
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
	[ -f "$ROOT/$panel_dir/$panel.panel" ] ||
		fail "$expected 面板固件不存在：$panel"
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
