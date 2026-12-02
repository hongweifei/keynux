#!/bin/sh
# 异地组网回归：配置写入、服务启停、地址查询与开机自启。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CLI="$ROOT/data/network/keynux-easytier"
WORK=$(mktemp -d /tmp/keynux-easytier.XXXXXX)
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
CONF="$WORK/easytier.toml"
mkdir -p "$BIN" "$UNITS" "$STATE"
: > "$UNITS/easytier.service"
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
restart)
	unit=$2
	printf 'restart %s\n' "$unit" >> "$KEYNUX_FAKE_LOG"
	: > "$KEYNUX_FAKE_UNITS/$unit.active"
	;;
stop)
	unit=$2
	printf 'stop %s\n' "$unit" >> "$KEYNUX_FAKE_LOG"
	rm -f "$KEYNUX_FAKE_UNITS/$unit.active"
	;;
enable)
	unit=$3
	printf 'enable %s\n' "$unit" >> "$KEYNUX_FAKE_LOG"
	: > "$KEYNUX_FAKE_UNITS/$unit.active"
	: > "$KEYNUX_FAKE_UNITS/$unit.enabled"
	;;
*)
	exit 1
	;;
esac
EOF

cat > "$BIN/easytier-core" <<'EOF'
#!/bin/sh
printf 'core %s\n' "$*" >> "$KEYNUX_FAKE_LOG"
EOF

cat > "$BIN/easytier-cli" <<'EOF'
#!/bin/sh
printf 'cli %s\n' "$*" >> "$KEYNUX_FAKE_LOG"
case "$*" in
"-o json node info")
	if [ -e "$KEYNUX_FAKE_STATE/ip" ]; then
		printf '{"peer_id": 1, "ipv4_addr": "10.126.126.5", "hostname": "keynux-h700"}\n'
	else
		printf '{"peer_id": 1, "ipv4_addr": "", "hostname": "keynux-h700"}\n'
	fi
	;;
"peer list")
	printf 'ipv4_addr  hostname  cost\n'
	printf '10.126.126.2  pc  1\n'
	;;
esac
EOF
chmod +x "$BIN/systemctl" "$BIN/easytier-core" "$BIN/easytier-cli"

run() {
	PATH="$BIN:$PATH" \
	KEYNUX_SYSTEMCTL="$BIN/systemctl" \
	KEYNUX_EASYTIER="$BIN/easytier-core" \
	KEYNUX_EASYTIER_CLI="$BIN/easytier-cli" \
	KEYNUX_EASYTIER_CONF="$CONF" \
	KEYNUX_SUDO= \
	KEYNUX_FAKE_UNITS="$UNITS" \
	KEYNUX_FAKE_STATE="$STATE" \
	KEYNUX_FAKE_LOG="$LOG" \
	sh "$CLI" "$@"
}

printf '== 配置与启动\n'
check "未配置时给出提示" "$(run status)" "异地组网：尚未配置，请先执行 keynux-easytier config 网络名称 网络密码"
run config kx-test secret-test tcp://public.easytier.cn:11010 >/dev/null
check "配置写入网络名称" \
	"$(grep -c '^network_name = "kx-test"$' "$CONF" || true)" "1"
check "配置写入网络密码" \
	"$(grep -c '^network_secret = "secret-test"$' "$CONF" || true)" "1"
check "配置权限为 600" "$(stat -c '%a' "$CONF")" "600"
check "配置可被 EasyTier 校验" \
	"$(run up >/dev/null; grep -c '^core --check-config -c ' "$LOG" || true)" "1"
check "up 重启服务" \
	"$(grep -c '^restart easytier.service$' "$LOG" || true)" "1"
check "未取得地址时报告等待" "$(run status | sed -n '1p')" "异地组网：服务运行，等待地址"

printf '== 地址与断开\n'
: > "$STATE/ip"
check "取得地址后报告连接" \
	"$(run status | sed -n '1p')" "异地组网：已连接，地址 10.126.126.5"
check "ip 输出地址" "$(run ip)" "10.126.126.5"
run down >/dev/null
check "down 停止服务" \
	"$(grep -c '^stop easytier.service$' "$LOG" || true)" "1"
check "停止后报告未运行" "$(run status | sed -n '1p')" "异地组网：服务未运行"

printf '== 自启与边界\n'
run enable >/dev/null
check "enable 设置开机自启" \
	"$(grep -c '^enable easytier.service$' "$LOG" || true)" "1"
if run unknown >/dev/null 2>&1; then
	bad "未知命令返回非零"
else
	ok "未知命令返回非零"
fi
if run config bad secret http://example.com >/dev/null 2>&1; then
	bad "拒绝非 EasyTier 节点地址"
else
	ok "拒绝非 EasyTier 节点地址"
fi

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
