# Keynux 产品命令行公共层：路径约定、产品身份与系统事实读取。
# 本文件由 keynux 入口加载，不单独执行。

KX_ETC=${KEYNUX_ETC_DIR:-/etc/keynux}
KX_SHARE=${KEYNUX_SHARE_DIR:-/usr/share/keynux}
KX_VERSION_FILE=${KEYNUX_VERSION_FILE:-$KX_SHARE/version}
KX_PLATFORM_MARKER=${KEYNUX_PLATFORM_MARKER:-$KX_ETC/platform}
KX_DEVICE_MARKER=${KEYNUX_DEVICE_MARKER:-$KX_ETC/device}
KX_DEVICE_DIR=${KEYNUX_DEVICE_DIR:-$KX_ETC/devices}
KX_FALLBACK_DEVICE_DIR=${KEYNUX_FALLBACK_DEVICE_DIR:-$KX_SHARE/devices}
KX_PLATFORM_DIR=${KEYNUX_PLATFORM_DIR:-$KX_SHARE/platforms}
KX_UPDATE_STATE_DIR=${KEYNUX_UPDATE_STATE:-/var/lib/keynux/updates}
KX_POWER_SUPPLY_DIR=${KEYNUX_POWER_SUPPLY_DIR:-/sys/class/power_supply}
KX_BOOT_DIR=${KEYNUX_BOOT_DIR:-/boot}
KX_OS_RELEASE=${KEYNUX_OS_RELEASE:-/etc/os-release}

KX_DEVICE_PROFILE=
KX_STATE_READ=0
KX_STATE_CACHE=

# 平台与机型字段库由 keynux-boot 安装；缺失时产品入口仍可显示基础信息。
if [ -r "${KEYNUX_PROFILE_LIB:-/usr/lib/keynux/device-profile.sh}" ]; then
	# shellcheck disable=SC1091
	. "${KEYNUX_PROFILE_LIB:-/usr/lib/keynux/device-profile.sh}"
fi

kx_trim() {
	printf '%s' "$1" | sed 's/^[[:space:]]*//;s/[[:space:]]*$//'
}

# 输出第一行非空值，供版本与标记文件使用。
kx_first_line() {
	[ -r "$1" ] || return 1
	awk 'NF { sub(/^[[:space:]]+/, ""); sub(/[[:space:]]+$/, ""); print; exit }' "$1"
}

kx_version() {
	if [ -r "$KX_VERSION_FILE" ]; then
		awk 'NR == 1 {
			value = $0
			sub(/^keynux[ -]*/, "", value)
			gsub(/[ \t\r\n]/, "", value)
			if (value != "") {
				print value
				found = 1
				exit
			}
		}
		END { exit found ? 0 : 1 }' "$KX_VERSION_FILE"
		return $?
	fi
	pacman_command=${KEYNUX_PACMAN:-pacman}
	if command -v "$pacman_command" >/dev/null 2>&1; then
		value=$("$pacman_command" -Q keynux-meta 2>/dev/null |
			awk 'NR == 1 { print $2; exit }') || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	return 1
}

# 桌面会话状态单行 JSON；缓存一次，避免状态页重复连接 IPC。
kx_state() {
	if [ "$KX_STATE_READ" -eq 1 ]; then
		printf '%s' "$KX_STATE_CACHE"
		return 0
	fi
	KX_STATE_READ=1
	if command -v keynuxctl >/dev/null 2>&1; then
		KX_STATE_CACHE=$(keynuxctl state 2>/dev/null) || KX_STATE_CACHE=
	else
		KX_STATE_CACHE=
	fi
	printf '%s' "$KX_STATE_CACHE"
}

kx_device_id() {
	if [ -n "${KEYNUX_DEVICE:-}" ]; then
		printf '%s\n' "$KEYNUX_DEVICE"
		return 0
	fi
	if [ -r "$KX_DEVICE_MARKER" ]; then
		value=$(kx_first_line "$KX_DEVICE_MARKER") || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	value=$(printf '%s' "$(kx_state)" |
		sed -n 's/.*"device":{"id":"\([^"]*\)".*/\1/p' | head -1)
	if [ -n "$value" ]; then
		printf '%s\n' "$value"
		return 0
	fi
	printf 'generic\n'
}

# 按 id 在系统目录与只读描述目录中查找机型文件，结果写入 KX_DEVICE_PROFILE。
kx_profile_for_device() {
	KX_DEVICE_PROFILE=
	id=$(kx_device_id)
	for directory in "$KX_DEVICE_DIR" "$KX_FALLBACK_DEVICE_DIR"; do
		[ -n "$id" ] || continue
		if [ -r "$directory/$id.conf" ]; then
			KX_DEVICE_PROFILE=$directory/$id.conf
			return 0
		fi
	done
	return 1
}

kx_profile_value() {
	[ -n "$KX_DEVICE_PROFILE" ] || return 1
	command -v profile_value >/dev/null 2>&1 || return 1
	profile_value "$KX_DEVICE_PROFILE" "$1"
}

kx_device_name() {
	if kx_profile_for_device; then
		value=$(kx_profile_value name) || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	kx_device_id
}

kx_platform_id() {
	if [ -n "${KEYNUX_PLATFORM:-}" ]; then
		printf '%s\n' "$KEYNUX_PLATFORM"
		return 0
	fi
	if [ -r "$KX_PLATFORM_MARKER" ]; then
		value=$(kx_first_line "$KX_PLATFORM_MARKER") || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	if kx_profile_for_device; then
		value=$(kx_profile_value platform) || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	return 1
}

kx_platform_name() {
	platform=$(kx_platform_id) || platform=
	if [ -n "$platform" ] && [ -r "$KX_PLATFORM_DIR/$platform.conf" ] &&
			command -v profile_value >/dev/null 2>&1; then
		value=$(profile_value "$KX_PLATFORM_DIR/$platform.conf" name) || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	printf '%s\n' "${platform:-未知平台}"
}

kx_uptime() {
	[ -r /proc/uptime ] || {
		printf '未知'
		return 0
	}
	value=$(cut -d' ' -f1 /proc/uptime 2>/dev/null) || value=0
	seconds=${value%%.*}
	case "$seconds" in
	''|*[!0-9]*) seconds=0 ;;
	esac
	days=$((seconds / 86400))
	hours=$(((seconds % 86400) / 3600))
	minutes=$(((seconds % 3600) / 60))
	if [ "$days" -gt 0 ]; then
		printf '%d 天 %d 小时' "$days" "$hours"
	elif [ "$hours" -gt 0 ]; then
		printf '%d 小时 %d 分' "$hours" "$minutes"
	else
		printf '%d 分' "$minutes"
	fi
}

kx_format_kib() {
	LC_ALL=C awk -v value="$1" 'BEGIN {
		if (value >= 1048576) {
			printf "%.1f GiB", value / 1048576
		} else if (value >= 1024) {
			printf "%.0f MiB", value / 1024
		} else {
			printf "%d KiB", value
		}
	}'
}

# 输出根分区总容量与可用容量（KiB）。
kx_storage_kib() {
	df_command=${KEYNUX_DF:-df}
	line=$("$df_command" -Pk / 2>/dev/null |
		awk 'NR == 2 { print $(NF - 4) " " $(NF - 2); exit }') || line=
	set -- $line
	printf '%s %s\n' "${1:-0}" "${2:-0}"
}

kx_os_name() {
	if [ -r "$KX_OS_RELEASE" ]; then
		value=$(sed -n 's/^PRETTY_NAME=\"\{0,1\}\([^\"]*\)\"\{0,1\}$/\1/p' \
			"$KX_OS_RELEASE" | head -1)
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	printf 'Arch Linux\n'
}

kx_net_summary() {
	if command -v keynux-net >/dev/null 2>&1; then
		value=$(keynux-net status --short 2>/dev/null) || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	for path in /sys/class/net/*; do
		[ -e "$path/wireless" ] || continue
		name=${path##*/}
		state=$(cat "$path/operstate" 2>/dev/null || true)
		if [ "$state" = "up" ]; then
			printf 'WLAN 已连接（%s）\n' "$name"
		else
			printf 'WLAN 未连接（%s）\n' "$name"
		fi
		return 0
	done
	printf '未检测到无线网卡\n'
}

kx_bluetooth_summary() {
	if command -v keynux-bt >/dev/null 2>&1; then
		value=$(keynux-bt status --short 2>/dev/null) || value=
		if [ -n "$value" ]; then
			printf '%s\n' "$value"
			return 0
		fi
	fi
	if [ -e /sys/class/bluetooth/hci0 ]; then
		if command -v bluetoothctl >/dev/null 2>&1; then
			printf '蓝牙控制器可用\n'
		else
			printf '未安装蓝牙组件\n'
		fi
	else
		printf '未检测到蓝牙\n'
	fi
}

kx_battery_summary() {
	for path in "$KX_POWER_SUPPLY_DIR"/BAT*; do
		[ -r "$path/capacity" ] || continue
		capacity=$(cat "$path/capacity" 2>/dev/null || true)
		status=$(cat "$path/status" 2>/dev/null || true)
		case "$status" in
		Charging) state=充电中 ;;
		Full) state=已充满 ;;
		Discharging) state=放电 ;;
		*) state= ;;
		esac
		if [ -n "$state" ]; then
			printf '%s%%（%s）\n' "$capacity" "$state"
		else
			printf '%s%%\n' "$capacity"
		fi
		return 0
	done
	printf '未检测到电池\n'
}

kx_service_summary() {
	if command -v keynux-service >/dev/null 2>&1; then
		list=$(keynux-service --plain list 2>/dev/null) || list=
		if [ -n "$list" ]; then
			printf '%s\n' "$list" | awk -F '\t' '
				{ registered++ }
				$6 == 1 { running++ }
				END {
					printf "%d 项运行 / %d 项登记", running + 0,
						registered + 0
				}'
			return 0
		fi
	fi
	printf '服务登记表不可读\n'
}

kx_update_summary() {
	current=$KX_UPDATE_STATE_DIR/current
	if [ -r "$current" ]; then
		value=$(sed -n 's/^version=//p' "$current" | head -1)
		if [ -n "$value" ]; then
			printf '最近更新 %s\n' "$value"
			return 0
		fi
		printf '存在更新记录\n'
		return 0
	fi
	printf '未应用离线更新\n'
}

kx_desktop_summary() {
	state=$(kx_state)
	if [ -z "$state" ]; then
		printf '桌面未运行\n'
		return 0
	fi
	views=$(printf '%s' "$state" |
		sed -n 's/.*"views":\([0-9][0-9]*\).*/\1/p' | head -1)
	layout=$(printf '%s' "$state" |
		sed -n 's/.*"layout":"\([^"]*\)".*/\1/p' | head -1)
	case "$layout" in
	kiosk) layout_name=独占 ;;
	tabbed) layout_name=标签 ;;
	*) layout_name=未知 ;;
	esac
	printf '%s 个窗口 · %s布局\n' "${views:-0}" "$layout_name"
}
