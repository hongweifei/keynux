#!/bin/bash
# 平台镜像装配回归：平台字段、DTB 收集、启动分区布局与 extlinux 配置。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/image/device-profile.sh"
. "$ROOT/image/boot-files.sh"

PROFILE_DIR=$ROOT/data/devices
PLATFORM_DIR=$ROOT/data/platforms
KEYNUX_PLATFORM_DIR=$PLATFORM_DIR
PLATFORM=$PLATFORM_DIR/allwinner-h700.conf
VENDOR=$(platform_value "$PLATFORM" dtb_vendor)
BOOT_LABEL=$(platform_value "$PLATFORM" boot_label)
BOOT_CONSOLE=$(platform_value "$PLATFORM" boot_console)
H_ALIASES=$(profile_aliases "$PROFILE_DIR/rg35xx-h.conf")
H_ALIAS=${H_ALIASES%% *}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }
log() { :; }

EXPECTED="sun50i-h700-anbernic-rg35xx-2024.dtb
sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dtb
sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb
sun50i-h700-anbernic-rg35xx-plus-rev6-panel.dtb"
SP_DTB="sun50i-h700-anbernic-rg35xx-sp-v2-panel.dtb"

check "机型 id 数量" "$(profile_ids "$PROFILE_DIR"/*.conf | sort -u | wc -l)" "4"
check "DTB 去重数量" "$(boot_collect_dtbs "$PROFILE_DIR" | wc -l)" "5"
for dtb in $EXPECTED $SP_DTB; do
	check "收集 $dtb" "$(boot_collect_dtbs "$PROFILE_DIR" | grep -c "^$dtb$")" "1"
done

mkdir -p "$WORK/root/usr/lib/modules/test/dtb/$VENDOR"
for dtb in $EXPECTED $SP_DTB; do
	printf 'test %s\n' "$dtb" > "$WORK/root/usr/lib/modules/test/dtb/$VENDOR/$dtb"
done

boot_install "$WORK/root" "$WORK/root/boot" "$PROFILE_DIR"
for dtb in $EXPECTED $SP_DTB; do
	check "平铺安装 $dtb" "$([ -f "$WORK/root/boot/dtbs/$dtb" ] && echo yes || echo no)" "yes"
	check "厂商目录安装 $dtb" "$([ -f "$WORK/root/boot/dtbs/$VENDOR/$dtb" ] && echo yes || echo no)" "yes"
done

check "H 引导别名" "$(cmp -s "$WORK/root/boot/dtbs/$H_ALIAS" "$WORK/root/boot/dtbs/sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb" && echo same)" "same"
check "2024 基础设备树未被 rev6 覆盖" "$(cmp -s "$WORK/root/boot/dtbs/sun50i-h700-anbernic-rg35xx-2024.dtb" "$WORK/root/boot/dtbs/sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dtb" && echo same || echo different)" "different"
check "2024 引导别名指向基础设备树" "$(cmp -s "$WORK/root/boot/dtbs/sun50i-h700-rg35xx-2024.dtb" "$WORK/root/boot/dtbs/sun50i-h700-anbernic-rg35xx-2024.dtb" && echo same)" "same"
check "SP 引导别名" "$(cmp -s "$WORK/root/boot/dtbs/sun50i-h700-anbernic-rg35xx-sp.dtb" "$WORK/root/boot/dtbs/$SP_DTB" && echo same)" "same"
check "厂商目录引导别名" "$(cmp -s "$WORK/root/boot/dtbs/$VENDOR/$H_ALIAS" "$WORK/root/boot/dtbs/$VENDOR/sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb" && echo same)" "same"
check "别名不是符号链接" "$([ ! -L "$WORK/root/boot/dtbs/$H_ALIAS" ] && echo yes || echo no)" "yes"

boot_write_extlinux "$WORK/root/boot" "test-uuid" "$BOOT_CONSOLE"
printf 'test-image\n' > "$WORK/root/boot/Image"
boot_verify "$WORK/root/boot" "$PROFILE_DIR" >/dev/null
ok "启动分区严格装配校验"

boot_write_fstab "$WORK/root" "$BOOT_LABEL"
check "写入平台启动卷标" \
	"$(grep -c "^LABEL=$BOOT_LABEL /boot vfat " "$WORK/root/etc/fstab")" "1"
check "启动分区允许系统继续启动" \
	"$(grep -c 'nofail' "$WORK/root/etc/fstab")" "1"

mkdir -p "$WORK/missing/usr/lib/modules/test/dtb"
for dtb in $EXPECTED; do
	printf 'test %s\n' "$dtb" > "$WORK/missing/usr/lib/modules/test/dtb/$dtb"
done
if boot_install "$WORK/missing" "$WORK/missing/boot" "$PROFILE_DIR" >/dev/null 2>&1; then
	bad "缺少设备树时终止装配"
else
	ok "缺少设备树时终止装配"
fi

mkdir -p "$WORK/future-profiles" "$WORK/future-platforms" \
	"$WORK/future-root/usr/lib/modules/test/dtb/rockchip"
cat > "$WORK/future-platforms/rk3588.conf" <<'EOF'
id = rk3588
name = Rockchip RK3588
arch = aarch64
soc = rk3588
dtb_vendor = rockchip
EOF
cat > "$WORK/future-profiles/rk3588-board.conf" <<'EOF'
id = rk3588-board
platform = rk3588
dtb = rk3588-board.dtb
aliases = rk3588-board.dtb rk3588-vendor-board.dtb
EOF
printf 'future dtb\n' > "$WORK/future-root/usr/lib/modules/test/dtb/rockchip/rk3588-board.dtb"
KEYNUX_PLATFORM_DIR=$WORK/future-platforms \
	boot_install "$WORK/future-root" "$WORK/future-root/boot" "$WORK/future-profiles"
check "跨平台平铺安装" "$([ -f "$WORK/future-root/boot/dtbs/rk3588-board.dtb" ] && echo yes || echo no)" "yes"
check "跨平台厂商目录" "$([ -f "$WORK/future-root/boot/dtbs/rockchip/rk3588-board.dtb" ] && echo yes || echo no)" "yes"
check "跨平台引导别名" "$([ -f "$WORK/future-root/boot/dtbs/rockchip/rk3588-vendor-board.dtb" ] && echo yes || echo no)" "yes"

boot_write_extlinux "$WORK/root/boot" "test-uuid" "$BOOT_CONSOLE"
CONF=$WORK/root/boot/extlinux/extlinux.conf
check "extlinux 入口" "$(grep -c '^LABEL keynux$' "$CONF")" "1"
check "extlinux FDTDIR" "$(grep -c '^  FDTDIR /dtbs$' "$CONF")" "1"
check "extlinux 无固定 FDT" "$(grep -c '^  FDT /dtbs/' "$CONF" || true)" "0"
check "extlinux 根分区" "$(grep -c 'root=PARTUUID=test-uuid' "$CONF")" "1"
check "extlinux 平台 console" "$(grep -c "console=$BOOT_CONSOLE" "$CONF")" "1"

check "构建读取平台选择" "$(grep -c '^load_platform$' "$ROOT/image/build-image.sh")" "1"
check "构建按平台装配设备树" "$(grep -c 'PROFILE_STAGE' "$ROOT/image/build-image.sh" | awk '{print ($1 > 0)}')" "1"
check "构建调用启动装配" "$(grep -c 'boot_install "$WORK/mnt"' "$ROOT/image/build-image.sh")" "1"
check "构建校验启动分区" "$(grep -c 'boot_verify "$WORK/mnt/boot"' "$ROOT/image/build-image.sh")" "1"
check "构建写入启动挂载" "$(grep -c 'boot_write_fstab "$ROOT"' "$ROOT/image/build-image.sh")" "1"
check "构建产物按平台命名" "$(grep -c 'build/keynux-$PLATFORM.img' "$ROOT/image/build-image.sh")" "1"
check "启动装配不写死平台" "$(grep -Ec 'sun50i-h700|allwinner' "$ROOT/image/boot-files.sh" || true)" "0"
check "构建不写死分区几何" "$(grep -Ec 'start=8MiB|size=128MiB|seek=8 ' "$ROOT/image/build-image.sh" || true)" "0"
check "构建不写死卷标" "$(grep -Ec 'KEYNUX_BOOT|LABEL=KEYNUX|console=tty1' "$ROOT/image/build-image.sh" || true)" "0"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
