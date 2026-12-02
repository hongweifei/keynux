#!/bin/sh
# 启动分区事务回归：备份、未完成恢复、提交、回退与校验。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PROGRAM=$ROOT/data/boot/keynux-boot
WORK=$(mktemp -d "${TMPDIR:-/tmp}/keynux-boot-test.XXXXXX")
trap 'rm -rf "$WORK"' EXIT HUP INT TERM

export KEYNUX_BOOT_TEST=1
export KEYNUX_BOOT_REQUIRE_MOUNT=0
export KEYNUX_KERNEL_RELEASE=6.0-test
export KEYNUX_BOOT_DIR=$WORK/boot
export KEYNUX_BOOT_STATE=$WORK/state
export KEYNUX_MODULES_DIR=$WORK/modules
export KEYNUX_DEVICE_DIR=$WORK/profiles
export KEYNUX_PLATFORM_DIR=$WORK/platforms
export KEYNUX_PLATFORM_MARKER=$WORK/platform
export KEYNUX_PROFILE_LIB=$ROOT/data/boot/device-profile.sh

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }
run() { sh "$PROGRAM" "$@"; }

setup() {
	rm -rf "$KEYNUX_BOOT_DIR" "$KEYNUX_BOOT_STATE" "$KEYNUX_MODULES_DIR" \
		"$KEYNUX_DEVICE_DIR" "$KEYNUX_PLATFORM_DIR"
	rm -f "$KEYNUX_PLATFORM_MARKER"
	mkdir -p "$KEYNUX_BOOT_DIR/dtbs/allwinner" "$KEYNUX_BOOT_DIR/extlinux"
	mkdir -p "$KEYNUX_MODULES_DIR/6.0-test/kernel" "$KEYNUX_DEVICE_DIR" \
		"$KEYNUX_PLATFORM_DIR"
	cat > "$KEYNUX_PLATFORM_DIR/test-platform.conf" <<'EOF'
id = test-platform
name = Test Platform
arch = aarch64
soc = test-soc
dtb_vendor = allwinner
EOF
	printf 'old-Image\n' > "$KEYNUX_BOOT_DIR/Image"
	printf 'old-dtb\n' > "$KEYNUX_BOOT_DIR/dtbs/test.dtb"
	printf 'old-dtb\n' > "$KEYNUX_BOOT_DIR/dtbs/allwinner/test.dtb"
	printf 'old-alias\n' > "$KEYNUX_BOOT_DIR/dtbs/test-alias.dtb"
	printf 'old-alias\n' > "$KEYNUX_BOOT_DIR/dtbs/allwinner/test-alias.dtb"
	cat > "$KEYNUX_BOOT_DIR/extlinux/extlinux.conf" <<'EOF'
DEFAULT keynux
PROMPT 0
TIMEOUT 0

LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=test-root rw rootwait quiet
EOF
	cat > "$KEYNUX_DEVICE_DIR/test.conf" <<'EOF'
id = test
platform = test-platform
dtb = test.dtb
aliases = test.dtb test-alias.dtb
EOF
	printf 'old-module\n' > "$KEYNUX_MODULES_DIR/6.0-test/kernel/test.ko"
}

setup
run verify --strict >/dev/null
ok "初始启动分区通过严格校验"

setup
grep -v '^platform = ' "$KEYNUX_DEVICE_DIR/test.conf" > "$WORK/test.conf"
mv "$WORK/test.conf" "$KEYNUX_DEVICE_DIR/test.conf"
if run verify --strict >/dev/null 2>&1; then
	bad "机型缺少平台时严格校验失败"
else
	ok "机型缺少平台时严格校验失败"
fi

setup
cat > "$KEYNUX_PLATFORM_DIR/other-platform.conf" <<'EOF'
id = other-platform
name = Other Platform
arch = aarch64
soc = other-soc
dtb_vendor = othervendor
EOF
cat > "$KEYNUX_DEVICE_DIR/other.conf" <<'EOF'
id = other
platform = other-platform
dtb = other.dtb
aliases = other.dtb
EOF
printf 'test-platform\n' > "$KEYNUX_PLATFORM_MARKER"
run verify --strict >/dev/null
ok "按已安装平台过滤其他平台机型"
rm -f "$KEYNUX_DEVICE_DIR/test.conf"
if run verify --strict >/dev/null 2>&1; then
	bad "已安装平台没有机型时严格校验失败"
else
	ok "已安装平台没有机型时严格校验失败"
fi

setup
run begin >/dev/null
check "生成待处理事务" "$([ -f "$KEYNUX_BOOT_STATE/pending" ] && echo yes || echo no)" "yes"
check "备份旧内核" "$(cat "$KEYNUX_BOOT_STATE/txns/"*/boot/Image)" "old-Image"
check "备份旧模块" "$(cat "$KEYNUX_BOOT_STATE/txns/"*/modules/6.0-test/kernel/test.ko)" "old-module"

# 模拟安装中断：启动分区与模块都已被新包改写。
printf 'new-Image\n' > "$KEYNUX_BOOT_DIR/Image"
rm -rf "$KEYNUX_MODULES_DIR/6.0-test"
run recover >/dev/null
check "恢复旧内核" "$(cat "$KEYNUX_BOOT_DIR/Image")" "old-Image"
check "恢复旧模块" "$(cat "$KEYNUX_MODULES_DIR/6.0-test/kernel/test.ko")" "old-module"
check "清理待处理事务" "$([ -f "$KEYNUX_BOOT_STATE/pending" ] && echo yes || echo no)" "no"

setup
run begin >/dev/null
printf 'new-Image\n' > "$KEYNUX_BOOT_DIR/Image"
printf 'new-vendor-dtb\n' > "$KEYNUX_BOOT_DIR/dtbs/allwinner/test.dtb"
run commit >/dev/null
check "提交后无待处理事务" "$([ -f "$KEYNUX_BOOT_STATE/pending" ] && echo yes || echo no)" "no"
check "提交后保留回退备份" "$([ -f "$KEYNUX_BOOT_STATE/rollback" ] && echo yes || echo no)" "yes"
check "厂商设备树同步到扁平目录" "$(cat "$KEYNUX_BOOT_DIR/dtbs/test.dtb")" "new-vendor-dtb"
check "厂商设备树同步到别名" "$(cat "$KEYNUX_BOOT_DIR/dtbs/test-alias.dtb")" "new-vendor-dtb"

printf 'later-Image\n' > "$KEYNUX_BOOT_DIR/Image"
run rollback >/dev/null
check "回退旧内核" "$(cat "$KEYNUX_BOOT_DIR/Image")" "old-Image"

setup
run begin >/dev/null
rm -f "$KEYNUX_BOOT_DIR/dtbs/allwinner/test.dtb"
if run commit >/dev/null 2>&1; then
	bad "缺少规范设备树时拒绝提交"
else
	ok "缺少规范设备树时拒绝提交"
fi
run abort >/dev/null
check "中止后恢复旧内核" "$(cat "$KEYNUX_BOOT_DIR/Image")" "old-Image"
check "中止后清理事务" "$([ -f "$KEYNUX_BOOT_STATE/pending" ] && echo yes || echo no)" "no"

# 无待处理事务时，核心文件损坏仍可从回退备份恢复。
setup
run begin >/dev/null
run commit >/dev/null
rm -f "$KEYNUX_BOOT_DIR/Image"
run recover >/dev/null
check "开机恢复损坏的核心文件" "$(cat "$KEYNUX_BOOT_DIR/Image")" "old-Image"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
