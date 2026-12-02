#!/bin/sh
# 软件包服务回归：用伪造 pacman 验证清单、安装、卸载、权限拒绝与并发保护。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d /tmp/keynux-pkg.XXXXXX)
DAEMON_PID=""

cleanup() {
	if [ -n "$DAEMON_PID" ]; then
		kill "$DAEMON_PID" 2>/dev/null || true
		wait "$DAEMON_PID" 2>/dev/null || true
	fi
	rm -rf "$TMP"
}
trap cleanup EXIT INT TERM

mkdir -p "$TMP/catalog" "$TMP/repo" "$TMP/installed" "$TMP/state"
cat > "$TMP/catalog/firefox.app" <<'APP'
id=firefox
name=Firefox
package=firefox
comment=网页浏览器
category=增强
order=20
APP
cat > "$TMP/catalog/mpv.app" <<'APP'
id=mpv
name=mpv
package=mpv
requires=qt6-wayland
comment=视频播放器
category=增强
order=10
APP
cat > "$TMP/catalog/slow.app" <<'APP'
id=slow
name=Slow
package=slowpkg
comment=并发测试
category=工具
APP
touch "$TMP/repo/firefox" "$TMP/repo/mpv" "$TMP/repo/slowpkg"
i=1
while [ $i -le 16 ]; do
	touch "$TMP/repo/bulk$i"
	i=$((i + 1))
done
printf '1.0-1\n' > "$TMP/installed/pacman"

cat > "$TMP/pacman" <<'PACMAN'
#!/bin/sh
root=${KEYNUX_FAKE_ROOT:?}
case "$1" in
  -Q)
    if [ "${2:-}" = "--" ]; then
      [ -f "$root/installed/$3" ] || exit 1
      printf '%s %s\n' "$3" "$(cat "$root/installed/$3")"
      exit 0
    fi
    for file in "$root"/installed/*; do
      [ -f "$file" ] || continue
      printf '%s %s\n' "$(basename "$file")" "$(cat "$file")"
    done
    ;;
  -Qu) exit 0 ;;
  -Si) [ -f "$root/repo/$3" ] ;;
  -Ss)
    for file in "$root"/repo/*; do
      [ -f "$file" ] || continue
      name=$(basename "$file")
      printf 'extra/%s 1.0-1\n    %s package\n' "$name" "$name"
    done
    ;;
  -S|-Sy)
    [ "$1" = "-Sy" ] && touch "$root/sync-seen"
    shift
    for package in "$@"; do
      case "$package" in --*) continue ;; esac
      [ "$package" = slowpkg ] && sleep 1
      printf '1.0-1\n' > "$root/installed/$package"
    done
    ;;
  -Rns)
    shift
    for package in "$@"; do
      case "$package" in --*) continue ;; esac
      rm -f "$root/installed/$package"
    done
    ;;
  *) exit 2 ;;
esac
PACMAN
chmod +x "$TMP/pacman"

BUILD=${KEYNUX_PKG_BUILD:-"$TMP/bin"}
if [ ! -x "$TMP/bin/keynux-pkgd" ]; then
	mkdir -p "$TMP/bin"
	cc -O2 -std=c11 -D_GNU_SOURCE -I"$ROOT/src" -I"$ROOT/src/pkg" \
		-o "$TMP/bin/keynux-pkgd" "$ROOT/src/pkg/pkgd.c" \
		"$ROOT/src/pkg/common.c" "$ROOT/src/util/buf.c"
	cc -O2 -std=c11 -D_GNU_SOURCE -I"$ROOT/src/pkg" \
		-o "$TMP/bin/keynux-pkg" "$ROOT/src/pkg/ctl.c" \
		"$ROOT/src/pkg/common.c"
	BUILD="$TMP/bin"
fi
SOCKET="$TMP/state/pkg.sock"
PKG="$BUILD/keynux-pkg --socket $SOCKET"
KEYNUX_FAKE_ROOT="$TMP" "$BUILD/keynux-pkgd" \
	--socket "$SOCKET" --status "$TMP/state/pkg.status" \
	--log "$TMP/state/pkg.log" --catalog "$TMP/catalog" \
	--pacman "$TMP/pacman" --allow-unprivileged --skip-preflight \
	2>"$TMP/state/daemon.err" &
DAEMON_PID=$!

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }
contains() { if printf '%s' "$2" | grep -q "$3"; then ok "$1"; else bad "$1"; fi; }

i=0
while [ $i -lt 100 ] && [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	sleep 0.05
done

check "服务套接字就绪" "$([ -S "$SOCKET" ] && echo yes || echo no)" "yes"
check "初始状态空闲" "$($PKG status | sed -n 's/^状态：//p')" "空闲"
check "应用清单有三项" "$($PKG --plain apps | wc -l | tr -d ' ')" "3"
check "清单按分类与顺序排序" "$($PKG --plain apps | head -1 | cut -f1)" "mpv"
check "清单输出附加依赖" \
	"$($PKG --plain apps | awk -F '\t' '$1 == "mpv" { print $8 }')" "qt6-wayland"
check "Firefox 初始未安装" \
	"$($PKG --plain apps | awk -F '\t' '$1 == "firefox" { print $5 }')" "0"

$PKG install firefox >/dev/null
check "安装后版本落地" "$(cat "$TMP/installed/firefox")" "1.0-1"
check "安装刷新仓库索引" "$([ -f "$TMP/sync-seen" ] && echo yes || echo no)" "yes"
check "安装后清单标记已安装" \
	"$($PKG --plain apps | awk -F '\t' '$1 == "firefox" { print $5 }')" "1"
contains "操作日志记录安装" "$(cat "$TMP/state/pkg.log")" "firefox"

$PKG remove firefox >/dev/null
check "卸载后包文件移除" "$(test -e "$TMP/installed/firefox" && echo yes || echo no)" "no"

$PKG install firefox mpv >/dev/null
printf '0.9-1\n' > "$TMP/installed/firefox"
rm -f "$TMP/sync-seen"
$PKG upgrade >/dev/null
check "更新已安装的可选功能" "$(cat "$TMP/installed/firefox")" "1.0-1"
check "更新刷新仓库索引" "$([ -f "$TMP/sync-seen" ] && echo yes || echo no)" "yes"
printf '0.9-1\n' > "$TMP/installed/mpv"
$PKG upgrade mpv >/dev/null
check "按包名更新可选功能" "$(cat "$TMP/installed/mpv")" "1.0-1"
if $PKG upgrade missing >/dev/null 2>&1; then
	bad "拒绝更新未安装的包"
else
	ok "拒绝更新未安装的包"
fi
if $PKG upgrade pacman >/dev/null 2>&1; then
	bad "拒绝更新核心软件包"
else
	ok "拒绝更新核心软件包"
fi

bulk=""
i=1
while [ $i -le 16 ]; do
	bulk="$bulk bulk$i"
	i=$((i + 1))
done
$PKG install $bulk >/dev/null
check "单次安装 16 个包" "$(ls "$TMP/installed" | grep -c '^bulk')" "16"

if $PKG remove pacman >/dev/null 2>&1; then
	bad "拒绝卸载非清单软件包"
else
	ok "拒绝卸载非清单软件包"
fi
if $PKG install keynux-wm >/dev/null 2>&1; then
	bad "拒绝安装核心软件包"
else
	ok "拒绝安装核心软件包"
fi
if $PKG install '../evil' >/dev/null 2>&1; then
	bad "拒绝非法包名"
else
	ok "拒绝非法包名"
fi
if $PKG install missing >/dev/null 2>&1; then
	bad "拒绝仓库中不存在的包"
else
	ok "拒绝仓库中不存在的包"
fi

$PKG --no-wait install slowpkg >/dev/null
if $PKG --no-wait install firefox >/dev/null 2>&1; then
	bad "并发任务被拒绝"
else
	ok "并发任务被拒绝"
fi
$PKG status >/dev/null
sleep 1.5
check "慢任务完成后进入空闲" "$($PKG status | sed -n 's/^状态：//p')" "空闲"

contains "搜索返回仓库结果" "$($PKG search firefox)" "extra"
check "刷新命令成功" "$($PKG refresh >/dev/null; echo $?)" "0"

kill "$DAEMON_PID" 2>/dev/null || true
wait "$DAEMON_PID" 2>/dev/null || true
DAEMON_PID=""
if $PKG status >/dev/null 2>&1; then
	bad "服务停止后拒绝连接"
else
	ok "服务停止后拒绝连接"
fi

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
