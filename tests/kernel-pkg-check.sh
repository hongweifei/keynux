#!/usr/bin/env bash
# 检查 linux-keynux 包的结构与关键内容，不接触真机。
# 用法：tests/kernel-pkg-check.sh linux-keynux-7.2-1-aarch64.pkg.tar.zst
set -euo pipefail

pkg=${1:?请传入内核包路径}
[ -f "$pkg" ] || { echo "找不到 $pkg" >&2; exit 1; }

list=$(bsdtar -tf "$pkg")
for path in boot/Image boot/config-keynux boot/System.map-keynux \
            boot/dtbs/allwinner/sun50i-h700-anbernic-rg35xx-plus.dtb \
            boot/dtbs/allwinner/sun50i-h700-anbernic-rg35xx-plus-rev6-panel.dtb \
            usr/lib/modules/7.2.0/modules.dep; do
  grep -qx "$path" <<<"$list" || { echo "缺少 $path" >&2; exit 1; }
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bsdtar -xf "$pkg" -C "$work" boot/Image boot/dtbs/allwinner

magic=$(od -An -tx1 -j56 -N4 "$work/boot/Image" | tr -d ' \n')
[ "$magic" = "41524d64" ] || { echo "Image 头不是 ARM\\x64：$magic" >&2; exit 1; }

strings "$work/boot/Image" > "$work/image.strings"
grep -q 'PANEL-FIRMWARE' "$work/image.strings" || {
  echo "Image 未内嵌面板固件" >&2
  exit 1
}

for dtb in "$work"/boot/dtbs/allwinner/*.dtb; do
  dtc -I dtb -O dts -o /dev/null "$dtb" 2>/dev/null || {
    echo "设备树无法解析：$dtb" >&2
    exit 1
  }
done

echo "通过：$pkg"
