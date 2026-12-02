#!/bin/sh
# 异地组网回归：服务启动、登录、地址、断开与开机自启。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CLI="$ROOT/data/network/keynux-tailnet"
WORK=$(mktemp -d /tmp/keynux-tailnet.XXXXXX)
trap 'rm -rf "$WORK"' EXIT INT TERM

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

BIN="$WORK/bin"
UNITS="$WORK/units"
STATE="$WORK/state"
LOG="$WORK/actions.log"
mkdir -p "$BIN" "$UNITS" "$STATE"
: > "$UNITS/tailscaled.service"
: > "$LOG"

cat > "$BIN/systemctl" <<'EOF'
#!/bin/sh
unit=
case "${1:-}" in
cat)
	unit=$2
	[ -e "$KEYNUX_FAKE_UNITS/$unit" ]
	;;
is-active)
	[ "${2:-}" = "--quiet" ] && unit=$3 || unit=$2
	[ -e "$KEYNUX_FAKE_UNITS/$unit.active" ]
	;;
start)
	unit=$2
	printf 'start %s\n' "$unit" >> "$KEYNUX_FAKE_LOG"
	: > "$KEYNUX_FAKE_UNITS/$unit.active"
	;;
enable)
	unit=$2
	printf 'enable %s\n' "$unit" >> "$KEYNUX_FAKE_LOG"
	: > "$KEYNUX_FAKE_UNITS/$unit.enabled"
	;;
*)
	exit 1
	;;
esac
EOF

cat > "$BIN/tailscale" <<'EOF'
#!/bin/sh
printf 'tailscale %s\n' "$*" >> "$KEYNUX_FAKE_LOG"
case "${1:-}" in
ip)
	[ -e "$KEYNUX_FAKE_STATE/logged" ] && printf '100.64.0.2\n'
	;;
up)
	: > "$KEYNUX_FAKE_STATE/logged"
	;;
down)
	rm -f "$KEYNUX_FAKE_STATE/logged"
	;;
status)
	printf '100.64.0.2  keynux  keynux@  linux  -\n'
	;;
esac
EOF
chmod +x "$BIN/systemctl" "$BIN/tailscale"

run() {
	PATH="$BIN:$PATH" \
	KEYNUX_SYSTEMCTL="$BIN/systemctl" \
	KEYNUX_TAILSCALE="$BIN/tailscale" \
	KEYNUX_SUDO= \
	KEYNUX_FAKE_UNITS="$UNITS" \
	KEYNUX_FAKE_STATE="$STATE" \
	KEYNUX_FAKE_LOG="$LOG" \
	sh "$CLI" "$@"
}

printf '== 状态与登录\n'
check "未运行服务给出提示" "$(run status)" "Tailscale：服务未运行"
check "up 启动服务并传入认证密钥" \
	"$(run up tskey-auth-test >/dev/null; grep -c '^start tailscaled.service$' "$LOG")" "1"
check "up 传递认证密钥" \
	"$(grep -c '^tailscale up --auth-key tskey-auth-test$' "$LOG" || true)" "1"
check "登录后报告地址" \
	"$(run status | sed -n '1p')" "Tailscale：已连接，地址 100.64.0.2"
check "ip 输出地址" "$(run ip)" "100.64.0.2"

printf '== 断开与自启\n'
run down >/dev/null
check "down 调用 tailscale" \
	"$(grep -c '^tailscale down$' "$LOG" || true)" "1"
check "断开后保留服务并显示未登录" \
	"$(run status | sed -n '1p')" "Tailscale：服务运行，尚未登录"
run enable >/dev/null
check "enable 设置开机自启" \
	"$(grep -c '^enable tailscaled.service$' "$LOG" || true)" "1"

printf '== 边界\n'
check "无密钥登录使用二维码授权" \
	"$(run up >/dev/null; grep -c '^tailscale up --qr$' "$LOG" || true)" "1"
if run unknown >/dev/null 2>&1; then
	bad "未知命令返回非零"
else
	ok "未知命令返回非零"
fi

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
