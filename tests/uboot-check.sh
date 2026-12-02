#!/bin/sh
set -eu

# 检查 dist/ 下两种 H700 U-Boot 的基本结构。
# 用法：tests/uboot-check.sh [dist 目录]

DIST="${1:-dist}"
fail=0

check() {
    name=$1
    bin="$DIST/$name"
    if [ ! -f "$bin" ]; then
        echo "缺失: $bin"
        fail=1
        return
    fi
    if [ "$(dd if="$bin" bs=1 skip=4 count=4 2>/dev/null)" != "eGON" ]; then
        echo "$name: 偏移 4 不是 eGON"
        fail=1
    fi
    dd if="$bin" of="/tmp/uboot-fit-$$.bin" bs=1k skip=40 status=none
    strings "/tmp/uboot-fit-$$.bin" > "/tmp/uboot-fit-$$.txt"
    if ! grep -q "ARM Trusted Firmware" "/tmp/uboot-fit-$$.txt"; then
        echo "$name: FIT 中未找到 BL31"
        fail=1
    fi
    if ! grep -q "U-Boot" "/tmp/uboot-fit-$$.txt"; then
        echo "$name: FIT 中未找到 U-Boot"
        fail=1
    fi
    rm -f "/tmp/uboot-fit-$$.bin" "/tmp/uboot-fit-$$.txt"
}

check u-boot-sunxi-with-spl-lpddr4.bin
check u-boot-sunxi-with-spl-lpddr3.bin

if cmp -s "$DIST/u-boot-sunxi-with-spl-lpddr4.bin" "$DIST/u-boot-sunxi-with-spl-lpddr3.bin"; then
    echo "两种 DRAM 变体内容相同，配置未生效"
    fail=1
fi

if [ "$fail" -ne 0 ]; then
    echo "失败"
    exit 1
fi
echo "通过"
