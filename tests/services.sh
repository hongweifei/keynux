#!/bin/sh
# 网络服务管理回归：登记表解析、状态读取、启停动作与编号校验。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CLI="$ROOT/data/network/keynux-service"
CONF="$ROOT/data/network/services.conf"
WORK=$(mktemp -d /tmp/keynux-services.XXXXXX)
trap 'rm -rf "$WORK"' EXIT INT TERM

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

UNITS="$WORK/units"
LOG="$WORK/systemctl.log"
PROGRAM="$WORK/systemctl"
mkdir -p "$UNITS"
: > "$UNITS/sshd.service"
: > "$UNITS/smbd.service"
: > "$UNITS/standard.target"
: > "$UNITS/tailscaled.service"
: > "$UNITS/easytier.service"
: > "$UNITS/sshd.service.active"
: > "$UNITS/sshd.service.enabled"
: > "$LOG"
: > "$WORK/easytier-core"
chmod +x "$WORK/easytier-core"

cat > "$PROGRAM" <<'EOF'
#!/bin/sh
unit=
case "$1" in
cat)
	unit=$2
	[ -e "$KEYNUX_FAKE_UNITS/$unit" ]
	;;
is-active)
	[ "$2" = "--quiet" ] && unit=$3 || unit=$2
	[ -e "$KEYNUX_FAKE_UNITS/$unit.active" ]
	;;
is-enabled)
	[ "$2" = "--quiet" ] && unit=$3 || unit=$2
	[ -e "$KEYNUX_FAKE_UNITS/$unit.enabled" ]
	;;
start|stop|restart|enable|disable)
	unit=$2
	printf '%s %s\n' "$1" "$unit" >> "$KEYNUX_FAKE_LOG"
	case "$1" in
	start) : > "$KEYNUX_FAKE_UNITS/$unit.active" ;;
	stop) rm -f "$KEYNUX_FAKE_UNITS/$unit.active" ;;
	enable) : > "$KEYNUX_FAKE_UNITS/$unit.enabled" ;;
	disable) rm -f "$KEYNUX_FAKE_UNITS/$unit.enabled" ;;
	esac
	;;
*)
	exit 1
	;;
esac
EOF
chmod +x "$PROGRAM"

run() {
	PATH="$WORK:$PATH" \
	KEYNUX_SERVICES_CONF="$CONF" KEYNUX_SYSTEMCTL="$PROGRAM" \
		KEYNUX_SUDO= KEYNUX_FAKE_UNITS="$UNITS" \
		KEYNUX_FAKE_LOG="$LOG" sh "$CLI" "$@"
}

printf '== 登记表与状态\n'
output=$(run --plain list)
check "登记表包含七项服务" "$(printf '%s\n' "$output" | grep -c '^\(ssh\|samba\|vnc\|dlna\|tailscale\|easytier\|bluetooth\)	')" "7"
check "SSH 状态为已安装、运行、自启" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "ssh" { print $5 "/" $6 "/" $7 }')" \
	"1/1/1"
check "Samba 状态为已安装、停止、未自启" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "samba" { print $5 "/" $6 "/" $7 }')" \
	"1/0/0"
check "Tailscale 状态为已安装、停止、未自启" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "tailscale" { print $5 "/" $6 "/" $7 }')" \
	"1/0/0"
check "EasyTier 状态为已安装、停止、未自启" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "easytier" { print $5 "/" $6 "/" $7 }')" \
	"1/0/0"
check "VNC 状态为未安装" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "vnc" { print $5 }')" \
	"0"
check "蓝牙未安装时显示软件包" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "bluetooth" { print $5 "/" $8 }')" \
	"0/蓝牙设备"
check "端口读取正确" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "samba" { print $3 }')" \
	"445"
check "说明字段保留空格" \
	"$(printf '%s\n' "$output" | awk -F '\t' '$1 == "ssh" { print $8 }')" \
	"远程终端登录"

printf '== 启停与开机自启\n'
run start samba >/dev/null
check "start 写入 systemctl" "$(tail -1 "$LOG")" "start smbd.service"
check "Samba 启动后运行" \
	"$(run --plain status samba | awk -F '\t' '{ print $6 }')" "1"
run disable ssh >/dev/null
check "disable 取消 SSH 自启" \
	"$(run --plain status ssh | awk -F '\t' '{ print $7 }')" "0"
run stop ssh >/dev/null
check "stop 停止 SSH" \
	"$(run --plain status ssh | awk -F '\t' '{ print $6 }')" "0"

printf '== 边界\n'
rm -f "$WORK/easytier-core"
check "EasyTier 未安装时显示未安装" \
	"$(run --plain status easytier | awk -F '\t' '{ print $5 }')" "0"
if run start vnc >/dev/null 2>&1; then
	bad "未安装服务拒绝启动"
else
	ok "未安装服务拒绝启动"
fi
if run start '../ssh' >/dev/null 2>&1; then
	bad "非法编号拒绝执行"
else
	ok "非法编号拒绝执行"
fi
if run status unknown >/dev/null 2>&1; then
	bad "未知编号拒绝查询"
else
	ok "未知编号拒绝查询"
fi
check "拒绝路径未写入 systemctl" "$(grep -c 'vnc\|\.\.' "$LOG" || true)" "0"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
