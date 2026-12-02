#!/bin/sh
set -eu

# 构建 Keynux 的 H700 引导链：ATF BL31 + 两种 DRAM 配置的 U-Boot。
# 依赖：aarch64-linux-gnu-gcc、make、patch、curl、tar、bison、flex、swig、libssl-dev。
# 用法：在仓库根目录执行 ./packages/u-boot-keynux/build.sh
# 产物写入 dist/。

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
WORK="${WORK:-$ROOT/work/uboot}"
DIST="$ROOT/dist"
UBOOT_VERSION=v2026.10
ATF_VERSION=v2.15.0
CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
JOBS="${JOBS:-2}"
UBOOT_TAR="$WORK/u-boot-$UBOOT_VERSION.tar.gz"
ATF_TAR="$WORK/atf-$ATF_VERSION.tar.gz"

mkdir -p "$WORK" "$DIST"

fetch() {
    url=$1
    out=$2
    [ -f "$out" ] || curl -fL --retry 3 -o "$out" "$url"
}

fetch "https://codeload.github.com/u-boot/u-boot/tar.gz/refs/tags/$UBOOT_VERSION" "$UBOOT_TAR"
fetch "https://codeload.github.com/TrustedFirmware-A/trusted-firmware-a/tar.gz/refs/tags/$ATF_VERSION" "$ATF_TAR"

rm -rf "$WORK/u-boot-src" "$WORK/atf-src"
mkdir -p "$WORK/u-boot-src" "$WORK/atf-src"
tar -xf "$UBOOT_TAR" -C "$WORK/u-boot-src" --strip-components=1
tar -xf "$ATF_TAR" -C "$WORK/atf-src" --strip-components=1

patch -d "$WORK/atf-src" -p1 -F3 < "$ROOT/packages/u-boot-keynux/0001-sunxi-Don-t-enable-referenced-regulators.patch"
make -C "$WORK/atf-src" PLAT=sun50i_h616 bl31 -j"$JOBS" \
    CC="${CROSS_COMPILE}gcc" CROSS_COMPILE="$CROSS_COMPILE" CFLAGS="-ffat-lto-objects"

BL31="$WORK/atf-src/build/sun50i_h616/release/bl31.bin"
[ -f "$BL31" ]

patch -d "$WORK/u-boot-src" -p1 -F3 < "$ROOT/packages/u-boot-keynux/0001-sunxi-axp717-charge-only-boot.patch"
cp "$ROOT/packages/u-boot-keynux/anbernic_rg35xx_h700_lpddr4_defconfig" "$WORK/u-boot-src/configs/"
cp "$ROOT/packages/u-boot-keynux/anbernic_rg35xx_h700_lpddr3_defconfig" "$WORK/u-boot-src/configs/"

for variant in lpddr4 lpddr3; do
    build="$WORK/uboot-$variant"
    rm -rf "$build"
    make -C "$WORK/u-boot-src" O="$build" CROSS_COMPILE="$CROSS_COMPILE" \
        "anbernic_rg35xx_h700_${variant}_defconfig"
    make -C "$WORK/u-boot-src" O="$build" CROSS_COMPILE="$CROSS_COMPILE" \
        BL31="$BL31" -j"$JOBS"
    cp "$build/u-boot-sunxi-with-spl.bin" "$DIST/u-boot-sunxi-with-spl-$variant.bin"
done

sha256sum "$DIST"/u-boot-sunxi-with-spl-*.bin
