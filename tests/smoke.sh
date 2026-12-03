#!/bin/sh
# Keynux 无头冒烟测试：在无显示设备的环境验证窗口、标签、启动器、
# 屏幕键盘、缩放、截屏与退出流程。任何一项失败即以非零状态结束。
#
# 前提：build/keynux-wm 与 build/keynuxctl 已构建，foot 已安装。
# 可选：wvkbd 可执行文件，缺失时跳过屏幕键盘用例。
#
# 用法：
#   tests/smoke.sh
#   WVKBD=/path/to/wvkbd-mobintl tests/smoke.sh
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${KEYNUX_BUILD:-"$ROOT/build"}
if [ -x "$ROOT/data/network/keynux-service" ]; then
	PATH="$ROOT/data/network:$PATH"
	export PATH
	export KEYNUX_SERVICES_CONF="$ROOT/data/network/services.conf"
fi
WM="$BUILD/keynux-wm"
CTL="$BUILD/keynuxctl"
FOOT=$(command -v foot || true)
WVKBD=${WVKBD:-$(command -v wvkbd-mobintl || command -v wvkbd || true)}
WTYPE=${WTYPE:-$(command -v wtype || true)}

[ -x "$WM" ] || { echo "缺少 $WM，请先构建"; exit 2; }
[ -x "$CTL" ] || { echo "缺少 $CTL，请先构建"; exit 2; }
[ -n "$FOOT" ] || { echo "缺少 foot"; exit 2; }

RUNTIME=$(mktemp -d /tmp/keynux-smoke.XXXXXX)
HOME="$RUNTIME/home"
export HOME
mkdir -p "$HOME"
LOG="$RUNTIME/wm.log"
WM_LOG="$HOME/.local/state/keynux/keynux-wm.log"
CONF="$RUNTIME/keynux.conf"
SOCKET="$RUNTIME/keynux-wayland-0.sock"
POWER="$RUNTIME/power_supply"
mkdir -p "$POWER/BAT0" "$POWER/AC"
printf 'Battery\n' > "$POWER/BAT0/type"
printf '82\n' > "$POWER/BAT0/capacity"
printf 'Discharging\n' > "$POWER/BAT0/status"
printf 'Mains\n' > "$POWER/AC/type"
printf '0\n' > "$POWER/AC/online"

PASS=0
FAIL=0
WM_PID=""
APP_PIDS=""

cleanup() {
	for pid in $APP_PIDS; do kill "$pid" 2>/dev/null || true; done
	if [ -n "$WM_PID" ]; then kill "$WM_PID" 2>/dev/null || true; fi
	if [ "${KEYNUX_SMOKE_KEEP:-0}" = 1 ]; then
		printf '保留测试目录：%s\n' "$RUNTIME"
	else
		rm -rf "$RUNTIME"
	fi
}
trap cleanup EXIT INT TERM

ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

ctl() {
	KEYNUX_SOCKET="$SOCKET" "$CTL" "$@" 2>/dev/null
}

wkey() {
	WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR="$RUNTIME" \
		"$WTYPE" -s 50 "$@" 2>/dev/null
}

state_field() {
	# 从状态 JSON 中取单个数值字段
	ctl state | sed -n "s/.*\"$1\":\([0-9-]*\).*/\1/p"
}

state_active() {
	# 活动标签序号位于顶层 "active":N 后紧跟 "tabs"，与标签内部字段区分
	ctl state | sed -n 's/.*"active":\([0-9-]*\),.*/\1/p'
}

state_launcher() {
	# 从 "launcher":{...} 中取字段，避免与顶层的同名字段混淆
	ctl state | sed -n "s/.*\"launcher\":{[^}]*\"$1\":\([^,}]*\).*/\1/p"
}

state_settings() {
	# 从 "settings":{...} 中取字段
	ctl state | sed -n "s/.*\"settings\":{[^}]*\"$1\":\([^,}]*\).*/\1/p"
}

state_apps() {
	# 从 "apps":{...} 中取字段
	ctl state | sed -n "s/.*\"apps\":{[^}]*\"$1\":\([^,}]*\).*/\1/p" |
		tr -d '"'
}

state_services() {
	# 从 "services":{...} 中取字段
	ctl state | sed -n "s/.*\"services\":{[^}]*\"$1\":\([^,}]*\).*/\1/p" |
		tr -d '"'
}

state_power() {
	# 从 "power":{...} 中取字段
	ctl state | sed -n "s/.*\"power\":{[^}]*\"$1\":\([^,}]*\).*/\1/p" |
		tr -d '"'
}

state_ime() {
	# 从 "ime":{...} 中取字段
	ctl state | sed -n "s/.*\"ime\":{[^}]*\"$1\":\([^,}]*\).*/\1/p" |
		tr -d '"'
}

state_layout() {
	ctl state | sed -n 's/.*"layout":"\([a-z]*\)".*/\1/p'
}

state_device() {
	ctl state | sed -n "s/.*\"device\":{[^}]*\"$1\":\([^,}]*\).*/\1/p" |
		tr -d '"'
}

wait_socket() {
	i=0
	while [ $i -lt 50 ]; do
		if [ -S "$SOCKET" ]; then
			ok "IPC 套接字就绪"
			return 0
		fi
		i=$((i + 1))
		sleep 0.1
	done
	bad "IPC 套接字就绪"
	return 1
}

wait_views() {
	# wait_views <期望标签数> <描述>，每 100ms 重新读取状态，最多 5 秒
	want=$1
	label=$2
	i=0
	while [ $i -lt 50 ]; do
		if [ "$(state_field views)" = "$want" ]; then
			ok "$label"
			return 0
		fi
		i=$((i + 1))
		sleep 0.1
	done
	bad "$label（当前 $(state_field views) 个标签）"
	return 1
}

start_app() {
	WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR="$RUNTIME" "$FOOT" -a "$1" \
		>"$RUNTIME/$1.log" 2>&1 &
	APP_PIDS="$APP_PIDS $!"
}

cat > "$CONF" <<EOF
terminal = foot
osk_command = ${WVKBD:+$WVKBD -L 100}
layout_mode = tabbed
scale_mode = native
EOF

echo "== 启动合成器（无头 + pixman）"
export KEYNUX_DEVICE=rg35xx-h
if [ -d "$ROOT/data/devices" ]; then
	export KEYNUX_DEVICE_DIR="$ROOT/data/devices"
fi
XDG_RUNTIME_DIR="$RUNTIME" WLR_RENDERER=pixman \
	KEYNUX_POWER_SYSFS="$POWER" KEYNUX_POWER_DRY_RUN=1 \
	"$WM" -H -d -c "$CONF" >"$LOG" 2>&1 &
WM_PID=$!

wait_socket || { echo "--- 日志尾部"; tail -20 "$LOG"; exit 1; }

echo "== 窗口与标签"
check "初始标签数为 0" "$(state_field views)" "0"
check "状态 tabBar 为布尔值" \
	"$(ctl state | sed -n 's/.*"tabBar":\([^,]*\).*/\1/p')" "true"

echo "== 机型"
check "机型 id 为 rg35xx-h" "$(state_device id)" "rg35xx-h"
check "机型名称为 RG35XX H" "$(state_device name)" "Anbernic RG35XX H"
check "机型宽度为 640" "$(state_device width)" "640"
check "机型标记摇杆" "$(state_device stick)" "true"

start_app smokeA
wait_views 1 "第一个窗口映射"
check "第一个窗口成为活动标签" "$(state_active)" "0"

start_app smokeB
wait_views 2 "第二个窗口映射"
check "新窗口成为活动标签" "$(state_active)" "1"

ctl tab.next >/dev/null
check "tab.next 循环到第一个标签" "$(state_active)" "0"

ctl tab.activate 1 >/dev/null
check "tab.activate 指定标签" "$(state_active)" "1"

echo "== 实体键盘快捷键"
if [ -n "$WTYPE" ]; then
	wkey -M alt -k Tab -m alt
	sleep 0.2
	check "Alt+Tab 切换到下一标签" "$(state_active)" "0"
	wkey -M alt -M shift -k Tab -m shift -m alt
	sleep 0.2
	check "Alt+Shift+Tab 切换到上一标签" "$(state_active)" "1"
	wkey -M logo -k space -m logo
	sleep 0.2
	check "Super+Space 打开启动器" "$(state_launcher open)" "true"
	wkey -M logo -k space -m logo
	sleep 0.2
	check "Super+Space 关闭启动器" "$(state_launcher open)" "false"
	start_app smokeC
	wait_views 3 "第三个窗口映射"
	wkey -M alt -k F4 -m alt
	wait_views 2 "Alt+F4 关闭当前窗口"
	wkey -k XF86PowerOff
	sleep 0.2
	check "电源键打开电源菜单" "$(state_power open)" "true"
	wkey -k XF86PowerOff
	sleep 0.2
	check "电源键关闭电源菜单" "$(state_power open)" "false"
else
	echo "  跳过：未找到 wtype"
fi

echo "== 启动器与提示"
ctl launcher.toggle >/dev/null
check "启动器打开后合成器存活" "$(state_field views)" "2"
ctl ui.key right >/dev/null
check "实体键盘右移启动器焦点" "$(state_launcher focus)" "1"
ctl ui.key b >/dev/null
check "实体键盘 B 关闭启动器" "$(state_launcher open)" "false"
check "关闭启动器后窗口数不变" "$(state_field views)" "2"

echo "== 设置中心"
ctl settings.open >/dev/null
check "设置中心已打开" "$(state_settings open)" "true"
check "设置中心包含 9 行" "$(state_settings count)" "9"
ctl ui.key a >/dev/null
check "设置中心切换窗口布局" "$(state_layout)" "kiosk"
ctl ui.key a >/dev/null
check "设置中心恢复窗口布局" "$(state_layout)" "tabbed"
ctl ui.key down >/dev/null
ctl ui.key down >/dev/null
ctl ui.key right >/dev/null
check "设置中心调整指针死区" "$(grep -c 'pointer_deadzone = 0.160' "$HOME/.config/keynux/keynux.conf" || true)" "1"
ctl ui.key b >/dev/null
check "设置中心返回启动器" "$(state_settings open)" "false"
check "设置中心返回后启动器可见" "$(state_launcher open)" "true"
ctl launcher.toggle >/dev/null

echo "== 应用管理"
ctl apps.open >/dev/null
check "应用管理已打开" "$(state_apps open)" "true"
check "应用管理初始焦点" "$(state_apps focus)" "0"
ctl ui.key b >/dev/null
check "应用管理返回启动器" "$(state_apps open)" "false"
check "应用管理关闭后启动器可见" "$(state_launcher open)" "true"
ctl settings.open >/dev/null
for _ in 1 2 3 4 5 6 7; do ctl ui.key down >/dev/null; done
ctl ui.key a >/dev/null
check "设置第 8 行打开应用管理" "$(state_apps open)" "true"
ctl ui.key b >/dev/null
check "从应用管理返回设置中心" "$(state_settings open)" "true"
ctl ui.key b >/dev/null
check "设置中心返回启动器" "$(state_launcher open)" "true"
ctl launcher.toggle >/dev/null

echo "== 网络与蓝牙"
ctl settings.open >/dev/null
for _ in 1 2 3 4 5 6 7 8; do ctl ui.key down >/dev/null; done
ctl ui.key a >/dev/null
check "设置第 9 行打开网络与蓝牙" "$(state_services open)" "true"
check "网络与蓝牙登记表包含 7 项" "$(state_services count)" "7"
check "网络与蓝牙默认焦点为 SSH" "$(state_services id)" "ssh"
check "网络与蓝牙识别 SSH 已安装" "$(state_services installed)" "true"
ctl services.reload >/dev/null
check "网络与蓝牙刷新后保持打开" "$(state_services open)" "true"
ctl ui.key b >/dev/null
check "从网络与蓝牙返回设置中心" "$(state_settings open)" "true"
ctl ui.key b >/dev/null
check "设置中心返回启动器" "$(state_launcher open)" "true"
ctl launcher.toggle >/dev/null

echo "== 电源"
check "读取到电池" "$(state_power battery)" "true"
check "电池容量为 82" "$(state_power capacity)" "82"
check "电池处于放电" "$(state_power batteryState)" "discharging"
check "电源菜单初始关闭" "$(state_power open)" "false"
ctl power.open >/dev/null
check "电源菜单已打开" "$(state_power open)" "true"
ctl ui.key down >/dev/null
check "电源菜单焦点下移" "$(state_power focus)" "1"
ctl ui.key b >/dev/null
check "电源菜单已关闭" "$(state_power open)" "false"
ctl power.suspend >/dev/null
check "休眠请求进入预览记录" "$(state_power lastAction)" "suspend"
check "预览模式不结束合成器" "$(state_field views)" "2"
printf '87\n' > "$POWER/BAT0/capacity"
printf 'Charging\n' > "$POWER/BAT0/status"
printf '1\n' > "$POWER/AC/online"
ctl power.refresh >/dev/null
check "刷新后容量为 87" "$(state_power capacity)" "87"
check "刷新后进入充电" "$(state_power batteryState)" "charging"
check "刷新后识别外接电源" "$(state_power acOnline)" "true"

echo "== 输入法"
check "text-input-v3 管理器已就绪" "$(state_ime manager)" "true"
check "输入法初始未接入" "$(state_ime method)" "false"
check "输入法初始未激活" "$(state_ime active)" "false"
ime_inputs=$(state_ime textInputs)
if [ "$ime_inputs" -ge 1 ]; then
	ok "客户端已注册文本输入"
else
	bad "客户端已注册文本输入（实际 $ime_inputs）"
fi
check "候选窗初始未创建" "$(state_ime popups)" "0"

echo "== 屏幕键盘"
if [ -n "$WVKBD" ]; then
	ctl kb.toggle >/dev/null
	sleep 1
	check "屏幕键盘已启动" "$(ctl state | sed -n 's/.*"osk":\(true\|false\).*/\1/p')" "true"
	ctl kb.hide >/dev/null
	sleep 0.5
	check "屏幕键盘已收起" "$(ctl state | sed -n 's/.*"osk":\(true\|false\).*/\1/p')" "false"
else
	echo "  跳过：未找到 wvkbd"
fi

echo "== 缩放"
ctl zoom.set fit >/dev/null
MODE=$(ctl state | sed -n 's/.*"zoom":"\([a-z]*\)".*/\1/p' | head -1)
case "$MODE" in
fit|native) ok "zoom.set fit 生效或按渲染器能力回退（$MODE）" ;;
*) bad "zoom.set fit 返回异常模式（$MODE）" ;;
esac

echo "== 截屏"
SHOT="$RUNTIME/shot\"quote.ppm"
ctl screenshot "$SHOT" >/dev/null
check "截图路径含双引号仍生成文件" \
	"$(test -s "$SHOT" && echo yes || echo no)" "yes"

echo "== 关闭与退出"
ctl tab.close >/dev/null
check "关闭一个标签后剩 1 个" "$(state_field views)" "1"
ctl tab.close >/dev/null
check "关闭全部标签" "$(state_field views)" "0"
check "窗口关闭后文本输入注销" "$(state_ime textInputs)" "0"

ctl "view.launch" "exec /usr/bin/foot" >/dev/null
wait_views 1 "view.launch 启动新窗口"
ime_inputs=$(state_ime textInputs)
if [ "$ime_inputs" -ge 1 ]; then
	ok "新窗口重新注册文本输入"
else
	bad "新窗口重新注册文本输入（实际 $ime_inputs）"
fi

ctl session.quit >/dev/null
i=0
while [ $i -lt 30 ] && kill -0 "$WM_PID" 2>/dev/null; do
	i=$((i + 1))
	sleep 0.1
done
if kill -0 "$WM_PID" 2>/dev/null; then
	bad "session.quit 后合成器退出"
else
	WM_PID=""
	ok "session.quit 后合成器退出"
fi

if grep -qE "Assertion|Segmentation fault" "$LOG"; then
	bad "日志无断言与段错误"
	grep -nE "Assertion|Segmentation fault" "$LOG" | head -5
else
	ok "日志无断言与段错误"
fi

if [ -s "$WM_LOG" ] && grep -q "Keynux 合成器启动" "$WM_LOG"; then
	ok "独立运行日志已写入"
else
	bad "独立运行日志已写入（$WM_LOG）"
fi

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
