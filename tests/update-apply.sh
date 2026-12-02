#!/bin/sh
# 更新器与启动事务的集成回归：成功提交、提交失败中止、回退顺序。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PROGRAM=$ROOT/data/update/keynux-update
WORK=$(mktemp -d "${TMPDIR:-/tmp}/keynux-update-apply.XXXXXX")
trap 'rm -rf "$WORK"' EXIT HUP INT TERM
PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

mkdir -p "$WORK/bin" "$WORK/cache" "$WORK/state"
cat > "$WORK/bin/id" <<'EOF'
#!/bin/sh
if [ "$1" = "-u" ]; then
	printf '0\n'
	exit 0
fi
exec /usr/bin/id "$@"
EOF
cat > "$WORK/bin/pacman" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" >> "$FAKE_PACMAN_LOG"
case "$1" in
	-Q)
		case "$2" in
			keynux-meta) printf 'keynux-meta 0.3.0\n' ;;
			keynux-wm) printf 'keynux-wm 0.3.0\n' ;;
			*) exit 1 ;;
		esac
		;;
	-U|-Rns) exit 0 ;;
esac
EOF
cat > "$WORK/bin/keynux-boot" <<'EOF'
#!/bin/sh
printf '%s\n' "$1" >> "$FAKE_BOOT_LOG"
[ "${FAKE_BOOT_FAIL:-}" = "$1" ] && exit 1
exit 0
EOF
chmod +x "$WORK/bin/id" "$WORK/bin/pacman" "$WORK/bin/keynux-boot"
printf 'old package\n' > "$WORK/cache/keynux-wm-0.3.0-1-any.pkg.tar.zst"
mkdir -p "$WORK/bundle/packages"
printf 'new package\n' > "$WORK/bundle/packages/keynux-wm-0.4.0-1-any.pkg.tar.zst"
checksum=$(sha256sum "$WORK/bundle/packages/keynux-wm-0.4.0-1-any.pkg.tar.zst" |
	awk '{ print $1 }')
cat > "$WORK/bundle/manifest" <<EOF
format = 1
version = 0.4.0
channel = stable
devices = rg35xx-h
package = keynux-wm 0.4.0-1 any keynux-wm-0.4.0-1-any.pkg.tar.zst $checksum
EOF
printf 'keynux 0.3.0\n' > "$WORK/version"

export PATH="$WORK/bin:$PATH"
export KEYNUX_UPDATE_STATE=$WORK/state
export KEYNUX_VERSION_FILE=$WORK/version
export KEYNUX_DEVICE=rg35xx-h
export KEYNUX_DEVICE_DIR=$ROOT/data/devices
export KEYNUX_PROFILE_LIB=$ROOT/data/boot/device-profile.sh
export KEYNUX_PACMAN=$WORK/bin/pacman
export KEYNUX_PACMAN_CACHE=$WORK/cache
export KEYNUX_BOOT_MANAGER=$WORK/bin/keynux-boot
export FAKE_PACMAN_LOG=$WORK/pacman.log
export FAKE_BOOT_LOG=$WORK/boot.log

"$PROGRAM" apply --yes --allow-unsigned "$WORK/bundle" >/dev/null
check "更新前备份启动分区" "$(sed -n '1p' "$FAKE_BOOT_LOG")" "begin"
check "更新后提交启动分区" "$(sed -n '2p' "$FAKE_BOOT_LOG")" "commit"
check "成功后记录当前版本" "$(sed -n 's/^version=//p' "$KEYNUX_UPDATE_STATE/current")" "0.4.0"

rm -rf "$KEYNUX_UPDATE_STATE"
mkdir -p "$KEYNUX_UPDATE_STATE"
: > "$FAKE_BOOT_LOG"
if FAKE_BOOT_FAIL=commit "$PROGRAM" apply --yes --allow-unsigned "$WORK/bundle" >/dev/null 2>&1; then
	bad "提交失败时返回非零"
else
	ok "提交失败时返回非零"
fi
check "提交失败后中止启动事务" "$(tail -1 "$FAKE_BOOT_LOG")" "abort"
check "提交失败后不记录当前版本" "$([ -e "$KEYNUX_UPDATE_STATE/current" ] && echo yes || echo no)" "no"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
