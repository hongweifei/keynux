# Keynux 环境诊断：只读取状态，不修改系统。

KX_DOCTOR_PASS=0
KX_DOCTOR_WARN=0
KX_DOCTOR_FAIL=0

kx_doctor_record() {
	level=$1
	label=$2
	detail=$3
	case "$level" in
	pass) KX_DOCTOR_PASS=$((KX_DOCTOR_PASS + 1)) ;;
	warn) KX_DOCTOR_WARN=$((KX_DOCTOR_WARN + 1)) ;;
	fail) KX_DOCTOR_FAIL=$((KX_DOCTOR_FAIL + 1)) ;;
	esac
	if [ "${KX_DOCTOR_PLAIN:-0}" -eq 1 ]; then
		printf '%s\t%s\t%s\n' "$level" "$label" "$detail"
	else
		case "$level" in
		pass) mark=通过 ;;
		warn) mark=警告 ;;
		fail) mark=失败 ;;
		esac
		printf '[%s] %s：%s\n' "$mark" "$label" "$detail"
	fi
}

kx_doctor() {
	version=$(kx_version 2>/dev/null) || version=
	if [ -n "$version" ]; then
		kx_doctor_record pass 产品版本 "$version"
	else
		kx_doctor_record warn 产品版本 "未找到 $KX_VERSION_FILE"
	fi

	platform=$(kx_platform_id 2>/dev/null) || platform=
	if [ -z "$platform" ]; then
		kx_doctor_record fail 平台描述 "未识别到平台"
	elif [ -r "$KX_PLATFORM_DIR/$platform.conf" ]; then
		kx_doctor_record pass 平台描述 "$platform"
	else
		kx_doctor_record fail 平台描述 "缺少 $KX_PLATFORM_DIR/$platform.conf"
	fi

	if [ -r "$KX_PLATFORM_MARKER" ]; then
		marker=$(kx_first_line "$KX_PLATFORM_MARKER") || marker=
		if [ "$marker" = "$platform" ]; then
			kx_doctor_record pass 平台标记 "$marker"
		else
			kx_doctor_record fail 平台标记 \
				"记录为 ${marker:-空}，识别为 ${platform:-空}"
		fi
	else
		kx_doctor_record warn 平台标记 "未写入 $KX_PLATFORM_MARKER"
	fi

	if kx_profile_for_device; then
		name=$(kx_profile_value name) || name=
		kx_doctor_record pass 机型描述 "${name:-$(kx_device_id)}"
	else
		kx_doctor_record warn 机型描述 "未找到 $(kx_device_id) 的描述文件"
	fi

	if [ -r "$KX_BOOT_DIR/extlinux/extlinux.conf" ]; then
		kx_doctor_record pass 启动分区 "$KX_BOOT_DIR/extlinux/extlinux.conf"
	else
		kx_doctor_record warn 启动分区 "未找到 $KX_BOOT_DIR/extlinux/extlinux.conf"
	fi

	update_key=${KEYNUX_UPDATE_KEY:-$KX_ETC/update-key.pub}
	if [ -r "$update_key" ]; then
		kx_doctor_record pass 更新公钥 "$update_key"
	else
		kx_doctor_record warn 更新公钥 "缺少 $update_key"
	fi

	set -- $(kx_storage_kib)
	available=${2:-0}
	if [ "$available" -ge 524288 ]; then
		kx_doctor_record pass 可用空间 "$(kx_format_kib "$available")"
	elif [ "$available" -ge 131072 ]; then
		kx_doctor_record warn 可用空间 \
			"$(kx_format_kib "$available")，更新至少需要 512 MiB"
	else
		kx_doctor_record fail 可用空间 \
			"$(kx_format_kib "$available")，低于 128 MiB"
	fi

	battery_found=0
	for path in "$KX_POWER_SUPPLY_DIR"/BAT*; do
		[ -r "$path/capacity" ] || continue
		battery_found=1
		capacity=$(cat "$path/capacity" 2>/dev/null || true)
		status=$(cat "$path/status" 2>/dev/null || true)
		case "$capacity" in
		''|*[!0-9]*) capacity=0 ;;
		esac
		if [ "$status" = "Discharging" ] && [ "$capacity" -lt 20 ]; then
			kx_doctor_record fail 电池 "电量 ${capacity}%，请接电源"
		elif [ "$capacity" -lt 40 ]; then
			kx_doctor_record warn 电池 "电量 ${capacity}%"
		else
			kx_doctor_record pass 电池 "电量 ${capacity}%（${status:-未知}）"
		fi
		break
	done
	if [ "$battery_found" -eq 0 ]; then
		kx_doctor_record warn 电池 "未检测到电池"
	fi

	systemctl_command=${KEYNUX_SYSTEMCTL:-systemctl}
	if command -v "$systemctl_command" >/dev/null 2>&1 &&
			"$systemctl_command" is-active --quiet keynux-pkgd 2>/dev/null; then
		kx_doctor_record pass 软件包服务 "keynux-pkgd 运行中"
	else
		kx_doctor_record warn 软件包服务 "keynux-pkgd 未运行"
	fi

	if [ -n "$(kx_state)" ]; then
		kx_doctor_record pass 桌面会话 "keynuxctl state 可读"
	else
		kx_doctor_record warn 桌面会话 "未连接桌面会话"
	fi

	if command -v keynux-update >/dev/null 2>&1; then
		kx_doctor_record pass 更新命令 "keynux-update 可用"
	else
		kx_doctor_record warn 更新命令 "keynux-update 未安装"
	fi

	if [ "${KX_DOCTOR_PLAIN:-0}" -eq 1 ]; then
		printf 'summary\t%d\t%d\t%d\n' "$KX_DOCTOR_PASS" "$KX_DOCTOR_WARN" \
			"$KX_DOCTOR_FAIL"
	else
		printf '\n通过 %d 项，警告 %d 项，失败 %d 项\n' \
			"$KX_DOCTOR_PASS" "$KX_DOCTOR_WARN" "$KX_DOCTOR_FAIL"
	fi
	[ "$KX_DOCTOR_FAIL" -eq 0 ]
}
