# Keynux 产品状态：总览、机器可读状态与关于信息。

KX_STATUS_VERSION=
KX_STATUS_DEVICE=
KX_STATUS_DEVICE_NAME=
KX_STATUS_PLATFORM=
KX_STATUS_ARCH=
KX_STATUS_KERNEL=
KX_STATUS_UPTIME=
KX_STATUS_NETWORK=
KX_STATUS_BLUETOOTH=
KX_STATUS_BATTERY=
KX_STATUS_STORAGE=
KX_STATUS_SERVICES=
KX_STATUS_UPDATE=
KX_STATUS_DESKTOP=

kx_collect_status() {
	KX_STATUS_VERSION=$(kx_version 2>/dev/null) || KX_STATUS_VERSION=
	KX_STATUS_DEVICE=$(kx_device_id)
	KX_STATUS_DEVICE_NAME=$(kx_device_name)
	KX_STATUS_PLATFORM=$(kx_platform_id 2>/dev/null) || KX_STATUS_PLATFORM=
	KX_STATUS_ARCH=$(uname -m 2>/dev/null) || KX_STATUS_ARCH=未知
	KX_STATUS_KERNEL=$(uname -r 2>/dev/null) || KX_STATUS_KERNEL=未知
	KX_STATUS_UPTIME=$(kx_uptime)
	KX_STATUS_NETWORK=$(kx_net_summary)
	KX_STATUS_BLUETOOTH=$(kx_bluetooth_summary)
	KX_STATUS_BATTERY=$(kx_battery_summary)
	set -- $(kx_storage_kib)
	KX_STATUS_STORAGE=$(printf '%s / %s 可用' \
		"$(kx_format_kib "${1:-0}")" "$(kx_format_kib "${2:-0}")")
	KX_STATUS_SERVICES=$(kx_service_summary)
	KX_STATUS_UPDATE=$(kx_update_summary)
	KX_STATUS_DESKTOP=$(kx_desktop_summary)
}

kx_print_dashboard() {
	kx_collect_status
	printf 'Keynux %s\n' "${KX_STATUS_VERSION:-未知版本}"
	printf '%s · %s · %s\n' "$KX_STATUS_DEVICE_NAME" \
		"${KX_STATUS_PLATFORM:-未知平台}" "$KX_STATUS_ARCH"
	printf '内核 %s · 已运行 %s\n' "$KX_STATUS_KERNEL" "$KX_STATUS_UPTIME"
	printf '\n'
	printf '网络    %s\n' "$KX_STATUS_NETWORK"
	printf '蓝牙    %s\n' "$KX_STATUS_BLUETOOTH"
	printf '电量    %s\n' "$KX_STATUS_BATTERY"
	printf '存储    %s\n' "$KX_STATUS_STORAGE"
	printf '服务    %s\n' "$KX_STATUS_SERVICES"
	printf '更新    %s\n' "$KX_STATUS_UPDATE"
	printf '桌面    %s\n' "$KX_STATUS_DESKTOP"
	printf '\n'
	printf '入口    keynux apps · services · update · doctor\n'
}

kx_print_status_plain() {
	kx_collect_status
	printf 'version\t%s\n' "${KX_STATUS_VERSION:-未知}"
	printf 'device\t%s\n' "$KX_STATUS_DEVICE"
	printf 'device_name\t%s\n' "$KX_STATUS_DEVICE_NAME"
	printf 'platform\t%s\n' "${KX_STATUS_PLATFORM:-未知}"
	printf 'arch\t%s\n' "$KX_STATUS_ARCH"
	printf 'kernel\t%s\n' "$KX_STATUS_KERNEL"
	printf 'uptime\t%s\n' "$KX_STATUS_UPTIME"
	printf 'network\t%s\n' "$KX_STATUS_NETWORK"
	printf 'bluetooth\t%s\n' "$KX_STATUS_BLUETOOTH"
	printf 'battery\t%s\n' "$KX_STATUS_BATTERY"
	printf 'storage\t%s\n' "$KX_STATUS_STORAGE"
	printf 'services\t%s\n' "$KX_STATUS_SERVICES"
	printf 'update\t%s\n' "$KX_STATUS_UPDATE"
	printf 'desktop\t%s\n' "$KX_STATUS_DESKTOP"
}

kx_print_about() {
	kx_collect_status
	printf 'Keynux %s\n' "${KX_STATUS_VERSION:-未知版本}"
	printf '发行版    %s\n' "$(kx_os_name)"
	printf '平台      %s（%s）\n' "$(kx_platform_name)" \
		"${KX_STATUS_PLATFORM:-未知}"
	printf '机型      %s（%s）\n' "$KX_STATUS_DEVICE_NAME" "$KX_STATUS_DEVICE"
	printf '架构      %s\n' "$KX_STATUS_ARCH"
	printf '内核      %s\n' "$KX_STATUS_KERNEL"
	printf '已运行    %s\n' "$KX_STATUS_UPTIME"
	printf '存储      %s\n' "$KX_STATUS_STORAGE"
	printf '更新      %s\n' "$KX_STATUS_UPDATE"
	printf '配置      %s\n' "$KX_ETC/keynux.conf"
}
