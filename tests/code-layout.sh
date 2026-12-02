#!/bin/sh
# 校验领域构建文件、IPC 边界、界面公共设施与源码登记的完整性。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PASS=0

fail() {
	printf '失败：%s\n' "$*" >&2
	exit 1
}

ok() {
	PASS=$((PASS + 1))
}

require_file() {
	[ -f "$1" ] || fail "缺少文件：${1#$ROOT/}"
	ok
}

require_grep() {
	grep -q "$2" "$1" || fail "${1#$ROOT/} 缺少：$2"
	ok
}

reject_grep() {
	if grep -rq "$2" "$1"; then
		fail "${1#$ROOT/} 仍包含：$2"
	fi
	ok
}

require_file "$ROOT/src/meson.build"
require_grep "$ROOT/meson.build" "subdir('src')"
reject_grep "$ROOT/meson.build" "src/core/app.c"

for domain in core shell input game ui ipc pkg util; do
	require_file "$ROOT/src/$domain/meson.build"
done

require_file "$ROOT/src/ipc/ipc_internal.h"
require_file "$ROOT/src/ipc/request.c"
require_file "$ROOT/src/ipc/state.c"
require_file "$ROOT/src/ipc/commands.c"
require_grep "$ROOT/src/ipc/ipc.c" "kx_ipc_command_execute"
require_grep "$ROOT/src/ipc/state.c" "kx_ipc_state_build"
require_grep "$ROOT/src/ipc/commands.c" "kx_ipc_command_execute"
reject_grep "$ROOT/src/ipc/ipc.c" "build_state"

require_file "$ROOT/src/ui/ui_kit.c"
require_file "$ROOT/src/ui/ui_kit.h"
reject_grep "$ROOT/src/ui" "#define COLOR_"
reject_grep "$ROOT/src/ui" "static lv_obj_t \*label("
reject_grep "$ROOT/src/ui" "static uint64_t hash_bytes("

require_file "$ROOT/src/util/buf.c"
require_file "$ROOT/src/util/buf.h"
require_grep "$ROOT/src/pkg/pkgd.c" "util/buf.h"
reject_grep "$ROOT/src/pkg/pkgd.c" "struct buffer"

for source in $(find "$ROOT/src" -name '*.c' | sort); do
	directory=$(dirname "$source")
	name=$(basename "$source")
	grep -q "'$name'" "$directory/meson.build" ||
		fail "${source#$ROOT/} 未登记到 ${directory#$ROOT/}/meson.build"
	ok
done

printf '通过 %d 项\n' "$PASS"
