#!/bin/sh
# 产品命令行入口回归：总览、诊断、统一子命令与退出码。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CLI="$ROOT/data/cli/keynux"
WORK=$(mktemp -d /tmp/keynux-cli.XXXXXX)
export WORK
trap 'rm -rf "$WORK"' EXIT INT TERM

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

BIN="$WORK/bin"
ETC="$WORK/etc"
SHARE="$WORK/share"
BOOT="$WORK/boot"
POWER="$WORK/power"
UPDATES="$WORK/updates"
LOG="$WORK/commands.log"
mkdir -p "$BIN" "$ETC" "$SHARE" "$BOOT/extlinux" "$POWER/BAT0" \
	"$UPDATES" "$SHARE"
printf 'keynux 0.4.0\n' > "$SHARE/version"
printf 'allwinner-h700\n' > "$ETC/platform"
printf 'test-public-key\n' > "$ETC/update-key.pub"
printf 'PRETTY_NAME="Arch Linux"\n' > "$SHARE/os-release"
: > "$BOOT/extlinux/extlinux.conf"
printf '86\n' > "$POWER/BAT0/capacity"
printf 'Charging\n' > "$POWER/BAT0/status"
printf 'version=0.4.0\n' > "$UPDATES/current"
printf '800000\n' > "$WORK/space"
: > "$LOG"

cat > "$BIN/uname" <<'EOF'
#!/bin/sh
case "${1:-}" in
-m) printf 'aarch64\n' ;;
-r) printf '7.2.0\n' ;;
*) printf 'Linux\n' ;;
esac
EOF

cat > "$BIN/df" <<'EOF'
#!/bin/sh
available=$(cat "$WORK/space")
printf 'Filesystem 1024-blocks Used Available Capacity Mounted on\n'
printf '/dev/root 1000000 200000 %s 20%% /\n' "$available"
EOF

cat > "$BIN/keynuxctl" <<'EOF'
#!/bin/sh
if [ "${1:-}" = "state" ]; then
	printf '%s\n' '{"ok":true,"views":2,"layout":"tabbed","device":{"id":"rg35xx-plus","name":"RG35XX Plus","width":640,"height":480}}'
	exit 0
fi
printf '%s\n' "$*" >> "$WORK/commands.log"
EOF

cat > "$BIN/keynux-net" <<'EOF'
#!/bin/sh
if [ "${1:-}" = "status" ] && [ "${2:-}" = "--short" ]; then
	printf 'WLAN 已连接：Keynux\n'
	exit 0
fi
printf 'net %s\n' "$*" >> "$WORK/commands.log"
EOF

cat > "$BIN/keynux-bt" <<'EOF'
#!/bin/sh
if [ "${1:-}" = "status" ] && [ "${2:-}" = "--short" ]; then
	printf 'BT 1\n'
	exit 0
fi
printf 'bt %s\n' "$*" >> "$WORK/commands.log"
EOF

cat > "$BIN/keynux-easytier" <<'EOF'
#!/bin/sh
printf 'easytier %s\n' "$*" >> "$WORK/commands.log"
if [ "${1:-}" = "status" ]; then
	printf '异地组网：已连接，地址 10.126.126.5\n'
fi
EOF

cat > "$BIN/keynux-tailnet" <<'EOF'
#!/bin/sh
printf 'tailnet %s\n' "$*" >> "$WORK/commands.log"
if [ "${1:-}" = "status" ]; then
	printf 'Tailscale：已连接，地址 100.64.0.2\n'
fi
EOF

cat > "$BIN/keynux-service" <<'EOF'
#!/bin/sh
if [ "${1:-}" = "--plain" ] && [ "${2:-}" = "list" ]; then
	printf 'ssh\tSSH\t22\tsshd.service\t1\t1\t1\t远程终端登录\n'
	printf 'samba\tSamba\t445\tsmbd.service\t1\t0\t0\t局域网文件共享\n'
	printf 'vnc\tVNC\t5900\twayvnc.service\t0\t0\t0\t远程桌面\n'
	printf 'dlna\tDLNA\t8200\tminidlna.service\t1\t0\t0\t媒体共享\n'
	printf 'tailscale\tTailscale\t41641\ttailscaled.service\t1\t0\t0\t异地组网\n'
	printf 'easytier\tEasyTier\t11010\teasytier.service\t1\t0\t0\t异地组网\n'
	printf 'bluetooth\t蓝牙\t-\tbluetooth.service\t0\t0\t0\t蓝牙设备\n'
	exit 0
fi
printf 'service %s\n' "$*" >> "$WORK/commands.log"
EOF

cat > "$BIN/keynux-pkg" <<'EOF'
#!/bin/sh
printf 'pkg %s\n' "$*" >> "$WORK/commands.log"
[ "${1:-}" = "install" ] && exit 7
exit 0
EOF

cat > "$BIN/keynux-update" <<'EOF'
#!/bin/sh
printf 'update %s\n' "$*" >> "$WORK/commands.log"
[ "${1:-}" = "status" ] && printf '版本：0.4.0\n'
exit 0
EOF

cat > "$BIN/keynux-boot" <<'EOF'
#!/bin/sh
printf 'boot %s\n' "$*" >> "$WORK/commands.log"
EOF

cat > "$BIN/keynux-guide" <<'EOF'
#!/bin/sh
if [ "$#" -eq 0 ]; then
	printf 'guide\n'
else
	printf 'guide %s\n' "$*"
fi >> "$WORK/commands.log"
EOF

cat > "$BIN/systemctl" <<'EOF'
#!/bin/sh
case "${1:-}" in
is-active) exit 0 ;;
*) exit 0 ;;
esac
EOF

chmod +x "$BIN"/*

run() {
	KEYNUX_LIB_DIR="$ROOT/data/cli/lib" \
	KEYNUX_ETC_DIR="$ETC" \
	KEYNUX_SHARE_DIR="$SHARE" \
	KEYNUX_VERSION_FILE="$SHARE/version" \
	KEYNUX_OS_RELEASE="$SHARE/os-release" \
	KEYNUX_BOOT_DIR="$BOOT" \
	KEYNUX_POWER_SUPPLY_DIR="$POWER" \
	KEYNUX_UPDATE_STATE="$UPDATES" \
	KEYNUX_PROFILE_LIB="$ROOT/data/boot/device-profile.sh" \
	KEYNUX_DEVICE=rg35xx-plus \
	KEYNUX_DEVICE_DIR="$ROOT/data/devices" \
	KEYNUX_PLATFORM_DIR="$ROOT/data/platforms" \
	KEYNUX_DF="$BIN/df" \
	KEYNUX_SYSTEMCTL="$BIN/systemctl" \
	PATH="$BIN:$PATH" \
	sh "$CLI" "$@"
}

field() {
	printf '%s\n' "$1" | awk -F '\t' -v key="$2" '$1 == key { print $2; exit }'
}

printf '== 版本与总览\n'
check "version 输出产品版本" "$(run version)" "0.4.0"
check "--version 输出产品版本" "$(run --version)" "0.4.0"
plain=$(run status --plain)
check "plain 版本字段" "$(field "$plain" version)" "0.4.0"
global_plain=$(run --plain)
check "全局 --plain 输出字段" "$(field "$global_plain" version)" "0.4.0"
check "plain 机型字段" "$(field "$plain" device)" "rg35xx-plus"
check "plain 机型名称" "$(field "$plain" device_name)" "Anbernic RG35XX Plus"
check "plain 平台字段" "$(field "$plain" platform)" "allwinner-h700"
check "plain 架构字段" "$(field "$plain" arch)" "aarch64"
check "plain 内核字段" "$(field "$plain" kernel)" "7.2.0"
check "plain 网络字段" "$(field "$plain" network)" "WLAN 已连接：Keynux"
check "plain 电量字段" "$(field "$plain" battery)" "86%（充电中）"
check "plain 服务字段" "$(field "$plain" services)" "1 项运行 / 7 项登记"
check "plain 更新字段" "$(field "$plain" update)" "最近更新 0.4.0"
check "plain 桌面字段" "$(field "$plain" desktop)" "2 个窗口 · 标签布局"

dashboard=$(run)
printf '%s\n' "$dashboard" | grep -q '^Keynux 0.4.0$' && ok "总览含产品名与版本" || bad "总览含产品名与版本"
printf '%s\n' "$dashboard" | grep -q 'Anbernic RG35XX Plus · allwinner-h700 · aarch64' && ok "总览含机型与平台" || bad "总览含机型与平台"
printf '%s\n' "$dashboard" | grep -q 'WLAN 已连接：Keynux' && ok "总览含网络状态" || bad "总览含网络状态"
printf '%s\n' "$dashboard" | grep -q '86%（充电中）' && ok "总览含电量状态" || bad "总览含电量状态"
printf '%s\n' "$dashboard" | grep -q '1 项运行 / 7 项登记' && ok "总览含服务统计" || bad "总览含服务统计"
printf '%s\n' "$dashboard" | grep -q '最近更新 0.4.0' && ok "总览含更新状态" || bad "总览含更新状态"

printf '\n== 关于\n'
about=$(run about)
printf '%s\n' "$about" | grep -q '^发行版    Arch Linux$' && ok "关于含发行版" || bad "关于含发行版"
printf '%s\n' "$about" | grep -q '平台      Allwinner H700' && ok "关于含平台名称" || bad "关于含平台名称"
printf '%s\n' "$about" | grep -q '机型      Anbernic RG35XX Plus（rg35xx-plus）' && ok "关于含机型名称" || bad "关于含机型名称"

printf '\n== 诊断\n'
if run doctor >/dev/null 2>&1; then ok "完整环境诊断通过"; else bad "完整环境诊断通过"; fi
doctor=$(run doctor)
printf '%s\n' "$doctor" | grep -q '通过 11 项，警告 0 项，失败 0 项' && ok "诊断统计为 11 项通过" || bad "诊断统计为 11 项通过"
doctor_plain=$(run doctor --plain)
check "诊断 plain 汇总" \
	"$(printf '%s\n' "$doctor_plain" | awk -F '\t' '$1 == "summary" { print $2 "/" $3 "/" $4 }')" \
	"11/0/0"

mv "$ETC/update-key.pub" "$WORK/update-key.pub"
doctor=$(run doctor)
printf '%s\n' "$doctor" | grep -q '\[警告\] 更新公钥' && ok "缺少更新公钥给出警告" || bad "缺少更新公钥给出警告"
run doctor >/dev/null 2>&1 && ok "警告不改变诊断退出码" || bad "警告不改变诊断退出码"
mv "$WORK/update-key.pub" "$ETC/update-key.pub"

printf 'other-platform\n' > "$ETC/platform"
if run doctor >/dev/null 2>&1; then bad "平台标记不匹配判定失败"; else ok "平台标记不匹配判定失败"; fi
printf 'allwinner-h700\n' > "$ETC/platform"

printf '1000\n' > "$WORK/space"
if run doctor >/dev/null 2>&1; then bad "空间不足判定失败"; else ok "空间不足判定失败"; fi
printf '800000\n' > "$WORK/space"

printf '10\n' > "$POWER/BAT0/capacity"
printf 'Discharging\n' > "$POWER/BAT0/status"
if run doctor >/dev/null 2>&1; then bad "低电量判定失败"; else ok "低电量判定失败"; fi
printf '86\n' > "$POWER/BAT0/capacity"
printf 'Charging\n' > "$POWER/BAT0/status"

printf '\n== 统一子命令\n'
: > "$LOG"
run apps list >/dev/null
check "apps list 映射到应用清单" "$(cat "$LOG")" "pkg apps"
: > "$LOG"
run apps --plain list >/dev/null
check "apps --plain 保留选项" "$(cat "$LOG")" "pkg --plain apps"
: > "$LOG"
run apps install firefox >/dev/null || true
check "apps install 传递包名" "$(cat "$LOG")" "pkg install firefox"
if run apps install firefox >/dev/null 2>&1; then
	bad "apps 退出码原样返回"
else
	ok "apps 退出码原样返回"
fi

: > "$LOG"
run services >/dev/null
check "services 默认列出服务" "$(cat "$LOG")" "service list"
: > "$LOG"
run services start ssh >/dev/null
check "services start 转发编号" "$(cat "$LOG")" "service start ssh"

: > "$LOG"
run network >/dev/null
check "network 默认查询状态" "$(cat "$LOG")" "net status"
: > "$LOG"
run network scan >/dev/null
check "network scan 转发参数" "$(cat "$LOG")" "net scan"
: > "$LOG"
run bluetooth >/dev/null
check "bluetooth 默认查询状态" "$(cat "$LOG")" "bt status"
: > "$LOG"
run tailnet >/dev/null
check "tailnet 默认查询状态" "$(cat "$LOG")" "tailnet status"
: > "$LOG"
run tailnet up >/dev/null
check "tailnet up 转发登录" "$(cat "$LOG")" "tailnet up"
: > "$LOG"
run easytier >/dev/null
check "easytier 默认查询状态" "$(cat "$LOG")" "easytier status"
: > "$LOG"
run easytier up >/dev/null
check "easytier up 转发重连" "$(cat "$LOG")" "easytier up"

: > "$LOG"
run update >/dev/null
check "update 默认查询状态" "$(cat "$LOG")" "update status"
: > "$LOG"
run update check /tmp/bundle >/dev/null
check "update check 转发包路径" "$(cat "$LOG")" "update check /tmp/bundle"
: > "$LOG"
run boot >/dev/null
check "boot 默认查询状态" "$(cat "$LOG")" "boot status"

: > "$LOG"
run open settings >/dev/null
check "open settings 打开设置中心" "$(cat "$LOG")" "settings.open"
: > "$LOG"
run open apps >/dev/null
check "open apps 打开应用管理" "$(cat "$LOG")" "apps.open"
: > "$LOG"
run open services >/dev/null
check "open services 打开网络服务" "$(cat "$LOG")" "services.open"
: > "$LOG"
run open launcher >/dev/null
check "open launcher 切换启动器" "$(cat "$LOG")" "launcher.toggle"
: > "$LOG"
run power suspend >/dev/null
check "power suspend 调用休眠" "$(cat "$LOG")" "power.suspend"

state=$(run state)
printf '%s\n' "$state" | grep -q '"views":2' && ok "state 输出桌面状态" || bad "state 输出桌面状态"
: > "$LOG"
run guide >/dev/null
check "guide 打开操作指引" "$(cat "$LOG")" "guide"

printf '\n== 帮助与桌面项\n'
run help >/dev/null 2>&1 && ok "help 正常退出" || bad "help 正常退出"
run help 2>&1 | grep -q '^用法：keynux' && ok "help 输出用法" || bad "help 输出用法"
if run unknown >/dev/null 2>&1; then bad "未知命令返回非零"; else ok "未知命令返回非零"; fi

DESKTOP="$ROOT/data/cli/keynux.desktop"
check "桌面项 Exec 指向 keynux" \
	"$(sed -n 's/^Exec=//p' "$DESKTOP")" "keynux"
check "桌面项使用终端" \
	"$(sed -n 's/^Terminal=//p' "$DESKTOP")" "true"
check "桌面项名称" \
	"$(sed -n 's/^Name\[zh_CN\]=//p' "$DESKTOP")" "系统"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
