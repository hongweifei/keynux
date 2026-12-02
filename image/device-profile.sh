#!/bin/sh
# 读取 data/devices/*.conf 的键值，供镜像构建与测试脚本共用。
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

profile_dtb() {
	if [ "$#" -ne 2 ]; then
		return 1
	fi
	if [ "$2" = "rev6" ]; then
		profile_value "$1" dtb_rev6
	else
		profile_value "$1" dtb
	fi
}
