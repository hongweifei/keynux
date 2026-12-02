#!/bin/sh
# 更新清单的校验、机型过滤、签名与 dry-run 回归。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PROGRAM=$ROOT/data/update/keynux-update
WORK=$(mktemp -d "${TMPDIR:-/tmp}/keynux-update-test.XXXXXX")
trap 'rm -rf "$WORK"' EXIT HUP INT TERM
PASS=0

ok() {
	PASS=$((PASS + 1))
}

expect_fail() {
	if "$@" >"$WORK/last.log" 2>&1; then
		cat "$WORK/last.log" >&2
		printf '失败：命令本应失败\n' >&2
		exit 1
	fi
	ok
}

make_bundle() {
	directory=$1
	version=$2
	device_list=$3
	mkdir -p "$directory/packages"
	printf 'fake package\n' > "$directory/packages/keynux-wm-$version-1-aarch64.pkg.tar.zst"
	checksum=$(sha256sum "$directory/packages/keynux-wm-$version-1-aarch64.pkg.tar.zst" |
		awk '{ print $1 }')
	cat > "$directory/manifest" <<EOF
format = 1
version = $version
channel = stable
devices = $device_list
package = keynux-wm $version-1 aarch64 keynux-wm-$version-1-aarch64.pkg.tar.zst $checksum
EOF
}

export KEYNUX_UPDATE_STATE=$WORK/state
export KEYNUX_VERSION_FILE=$WORK/version
export KEYNUX_DEVICE=rg35xx-h
export KEYNUX_DEVICE_DIR=$ROOT/data/devices
export KEYNUX_PROFILE_LIB=$ROOT/data/boot/device-profile.sh
printf 'keynux 0.3.0\n' > "$KEYNUX_VERSION_FILE"
mkdir -p "$KEYNUX_UPDATE_STATE"

make_bundle "$WORK/bundle" "0.4.0" "rg35xx-h rg35xx-plus"

output=$($PROGRAM check --allow-unsigned "$WORK/bundle")
printf '%s\n' "$output" | grep -q '机型：rg35xx-h'
printf '%s\n' "$output" | grep -q '更新版本：0.4.0'
printf '%s\n' "$output" | grep -q '可以更新'
ok

output=$($PROGRAM apply --dry-run --yes --allow-unsigned "$WORK/bundle")
printf '%s\n' "$output" | grep -q '仅执行检查'
ok

tar -czf "$WORK/bundle.tar.gz" -C "$WORK" bundle
output=$($PROGRAM check --allow-unsigned "$WORK/bundle.tar.gz")
printf '%s\n' "$output" | grep -q '更新版本：0.4.0'
ok

output=$($PROGRAM status)
printf '%s\n' "$output" | grep -q '机型：rg35xx-h'
printf '%s\n' "$output" | grep -q '版本：0.3.0'
ok

make_bundle "$WORK/wrong-device" "0.4.0" "rg35xx-plus"
expect_fail "$PROGRAM" check --allow-unsigned "$WORK/wrong-device"

printf 'tampered\n' > "$WORK/bundle/packages/keynux-wm-0.4.0-1-aarch64.pkg.tar.zst"
expect_fail "$PROGRAM" check --allow-unsigned "$WORK/bundle"

make_bundle "$WORK/signed" "0.4.0" "rg35xx-h"
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 \
	-out "$WORK/private.pem" >/dev/null 2>&1
openssl rsa -pubout -in "$WORK/private.pem" -out "$WORK/public.pem" \
	>/dev/null 2>&1
openssl dgst -sha256 -sign "$WORK/private.pem" \
	-out "$WORK/signed/manifest.sig" "$WORK/signed/manifest"
KEYNUX_UPDATE_KEY=$WORK/public.pem $PROGRAM check "$WORK/signed" >/dev/null
ok

printf 'tampered\n' >> "$WORK/signed/manifest"
expect_fail env KEYNUX_UPDATE_KEY=$WORK/public.pem "$PROGRAM" check "$WORK/signed"

make_bundle "$WORK/unsigned" "0.4.0" "rg35xx-h"
expect_fail "$PROGRAM" check "$WORK/unsigned"

grep -q 'boot_begin' "$PROGRAM" && ok
grep -q 'boot_commit' "$PROGRAM" && ok
grep -q 'boot_abort' "$PROGRAM" && ok
grep -q 'boot_rollback' "$PROGRAM" && ok

printf '通过 %d 项\n' "$PASS"
