#!/bin/sh
# 机型描述读取库：镜像装配、启动事务与测试共用同一套字段语义。

profile_value() {
	if [ "$#" -ne 2 ] || [ ! -f "$1" ]; then
		return 1
	fi
	awk -v key="$2" '
		/^[ \t]*#/ { next }
		{
			split($0, pair, "=")
			name = pair[1]
			gsub(/^[ \t]+|[ \t]+$/, "", name)
			if (name != key) { next }
			value = substr($0, index($0, "=") + 1)
			gsub(/^[ \t]+|[ \t]+$/, "", value)
			print value
			exit
		}
	' "$1"
}

profile_paths() {
	if [ "$#" -ne 1 ] || [ ! -d "$1" ]; then
		return 1
	fi
	find "$1" -maxdepth 1 -type f -name '*.conf' | sort
}

profile_ids() {
	local profile id
	for profile in "$@"; do
		id=$(profile_value "$profile" id) || continue
		[ -n "$id" ] && printf '%s\n' "$id"
	done
}

profile_dtb() {
	if [ "$#" -ne 2 ]; then
		return 1
	fi
	case "$2" in
		base) profile_value "$1" dtb ;;
		rev6) profile_value "$1" dtb_rev6 ;;
		*) return 1 ;;
	esac
}

profile_vendor() {
	if [ "$#" -ne 1 ]; then
		return 1
	fi
	profile_value "$1" vendor
}

profile_aliases() {
	if [ "$#" -ne 1 ]; then
		return 1
	fi
	profile_value "$1" aliases
}

profile_dtbs() {
	if [ "$#" -ne 1 ]; then
		return 1
	fi
	local key dtb
	for key in dtb dtb_rev6; do
		dtb=$(profile_value "$1" "$key") || continue
		[ -n "$dtb" ] && printf '%s\n' "$dtb"
	done
}
