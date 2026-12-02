#!/bin/sh
# 交换配置回归：zram、磁盘交换、systemd 单元与打包声明。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
SWAP="$ROOT/data/swap"
SERVICE="$SWAP/keynux-swap.service"
PKG="$ROOT/packages/keynux-swap/PKGBUILD"
INSTALL="$ROOT/packages/keynux-swap/keynux-swap.install"

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

if sh -n "$SWAP/keynux-swap"; then ok "交换脚本语法"; else bad "交换脚本语法"; fi
if sh -n "$SWAP/swap.conf"; then ok "交换配置语法"; else bad "交换配置语法"; fi
check "交换脚本可执行" "$([ -x "$SWAP/keynux-swap" ] && echo yes || echo no)" "yes"
check "zram 比例" "$(grep -c '^ZRAM_PERCENT=50$' "$SWAP/swap.conf" || true)" "1"
check "zram 上限" "$(grep -c '^ZRAM_MAX_MB=1024$' "$SWAP/swap.conf" || true)" "1"
check "磁盘交换大小" "$(grep -c '^SWAPFILE_MB=512$' "$SWAP/swap.conf" || true)" "1"
check "zram 优先级" "$(grep -c '^ZRAM_PRIORITY=100$' "$SWAP/swap.conf" || true)" "1"
check "交换文件优先级" "$(grep -c '^SWAPFILE_PRIORITY=10$' "$SWAP/swap.conf" || true)" "1"
check "服务随 multi-user 启动" "$(grep -c '^WantedBy=multi-user.target$' "$SERVICE" || true)" "1"
check "服务先于图形会话" "$(grep -c '^Before=keynux.service$' "$SERVICE" || true)" "1"
check "服务执行交换脚本" "$(grep -c '^ExecStart=/usr/bin/keynux-swap$' "$SERVICE" || true)" "1"
check "swappiness" "$(grep -c '^vm.swappiness = 100$' "$SWAP/90-keynux-swap.conf" || true)" "1"
check "安装脚本声明" "$(grep -c '^install=keynux-swap.install$' "$PKG" || true)" "1"
check "安装脚本启用服务" "$(grep -c 'systemctl enable keynux-swap.service' "$INSTALL" || true)" "1"
check "安装交换服务" "$(grep -c 'usr/lib/systemd/system/keynux-swap.service' "$PKG" || true)" "1"
check "依赖 util-linux" "$(grep -c "'util-linux'" "$PKG" || true)" "1"
check "依赖 kmod" "$(grep -c "'kmod'" "$PKG" || true)" "1"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
