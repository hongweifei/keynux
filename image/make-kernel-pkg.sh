#!/usr/bin/env bash
# 从已完成的构建目录装配 linux-keynux 包。
# 用法：KERNEL_SRC=... KBUILD=... ./image/make-kernel-pkg.sh
set -euo pipefail

KERNEL_SRC=${KERNEL_SRC:?请设置 KERNEL_SRC 指向 Linux 源码树}
KBUILD=${KBUILD:?请设置 KBUILD 指向 out-of-tree 构建目录}
OUT=${OUT:-$PWD/linux-keynux-7.2-1-aarch64.pkg.tar.zst}

pkgname=linux-keynux
pkgver=7.2
pkgrel=1
krel=7.2.0
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
pkgdir=$work/pkg

install -Dm644 "$KBUILD/arch/arm64/boot/Image" "$pkgdir/boot/Image"
install -Dm644 "$KBUILD/.config" "$pkgdir/boot/config-keynux"
install -Dm644 "$KBUILD/System.map" "$pkgdir/boot/System.map-keynux"

make -C "$KERNEL_SRC" O="$KBUILD" ARCH=arm64 \
  CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-} \
  INSTALL_MOD_PATH="$pkgdir/usr" INSTALL_MOD_STRIP=1 modules_install >/dev/null

for dtb in "$KBUILD"/arch/arm64/boot/dts/allwinner/sun50i-h700-anbernic-rg35xx-*.dtb; do
  install -Dm644 "$dtb" "$pkgdir/boot/dtbs/allwinner/$(basename "$dtb")"
done

rm -f "$pkgdir/usr/lib/modules/$krel/build" "$pkgdir/usr/lib/modules/$krel/source"
depmod -b "$pkgdir/usr" "$krel"

size=$(du -sb "$pkgdir" | cut -f1)
cat > "$pkgdir/.PKGINFO" <<PKGINFO
pkgname = $pkgname
pkgbase = $pkgname
pkgver = $pkgver-$pkgrel
pkgdesc = Keynux H700 内核（Linux 7.2 + DE33/TCON/panel-mipi 补丁）
url = https://keynux.invalid
builddate = $(date +%s)
packager = Keynux <keynux@invalid>
size = $size
arch = aarch64
license = GPL-2.0-only
license = custom
depend = kmod
PKGINFO

(
  cd "$pkgdir"
  bsdtar --uid 0 --gid 0 -czf "$work/mtree.gz" --format=mtree \
    --options='!all,use-set,type,uid,gid,mode,time,size,md5,sha256,link' .
  mv "$work/mtree.gz" .MTREE
  bsdtar --uid 0 --gid 0 -cf - .PKGINFO .MTREE boot usr | \
    zstd -T0 -19 -q -o "$OUT"
)

echo "输出 $OUT"
