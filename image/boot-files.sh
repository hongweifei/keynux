#!/bin/bash
# 多机型启动分区：收集 DTB、建立常见 U-Boot 文件名别名并写入 extlinux 配置。

boot_collect_dtbs() {
	if [ "$#" -ne 1 ] || [ ! -d "$1" ]; then
		return 1
	fi
	local profile list
	list=$(mktemp) || return 1
	if ! profile_paths "$1" > "$list"; then
		rm -f "$list"
		return 1
	fi
	while IFS= read -r profile; do
		profile_dtbs "$profile"
	done < "$list" | awk 'NF && !seen[$0]++'
	rm -f "$list"
}

boot_find_dtb() {
	if [ "$#" -ne 2 ] || [ ! -d "$1" ]; then
		return 1
	fi
	find "$1/usr/lib/modules" "$1/boot" -type f -name "$2" -print -quit 2>/dev/null
}

boot_install_dtbs() {
	if [ "$#" -ne 3 ]; then
		return 1
	fi
	local root=$1 boot=$2 directory=$3 profile vendor name source list
	mkdir -p "$boot/dtbs"
	list=$(mktemp) || return 1
	if ! profile_paths "$directory" > "$list"; then
		rm -f "$list"
		return 1
	fi
	while IFS= read -r profile; do
		vendor=$(profile_vendor "$profile") || vendor=
		case "$vendor" in
			*/* | .. | .)
				log "警告: 非法的设备树目录 $vendor"
				rm -f "$list"
				return 1
				;;
		esac
		for name in $(profile_dtbs "$profile"); do
			source=$(boot_find_dtb "$root" "$name")
			if [ -z "$source" ]; then
				log "警告: 未找到设备树 $name"
				rm -f "$list"
				return 1
			fi
			cp -f "$source" "$boot/dtbs/$name" || {
				rm -f "$list"
				return 1
			}
			if [ -n "$vendor" ]; then
				mkdir -p "$boot/dtbs/$vendor"
				cp -f "$source" "$boot/dtbs/$vendor/$name" || {
					rm -f "$list"
					return 1
				}
			fi
		done
	done < "$list"
	rm -f "$list"
}

boot_install_aliases() {
	if [ "$#" -ne 2 ]; then
		return 1
	fi
	local boot=$1 directory=$2 profile vendor dtb aliases source list boot_name
	list=$(mktemp) || return 1
	if ! profile_paths "$directory" > "$list"; then
		rm -f "$list"
		return 1
	fi
	while IFS= read -r profile; do
		vendor=$(profile_vendor "$profile") || vendor=
		dtb=$(profile_dtb "$profile" base) || continue
		aliases=$(profile_aliases "$profile") || aliases=
		[ -n "$dtb" ] || continue
		source=$boot/dtbs/$dtb
		if [ ! -f "$source" ]; then
			log "警告: 别名缺少设备树 $dtb"
			rm -f "$list"
			return 1
		fi
		for boot_name in $aliases; do
			[ "$boot_name" = "$dtb" ] && continue
			case "$boot_name" in
				*/* | .. | .)
					log "警告: 非法的设备树别名 $boot_name"
					rm -f "$list"
					return 1
					;;
			esac
			# FAT32 不支持符号链接，别名使用独立副本
			cp -f "$source" "$boot/dtbs/$boot_name" || {
				rm -f "$list"
				return 1
			}
			if [ -n "$vendor" ]; then
				cp -f "$source" "$boot/dtbs/$vendor/$boot_name" || {
					rm -f "$list"
					return 1
				}
			fi
		done
	done < "$list"
	rm -f "$list"
}

boot_write_extlinux() {
	if [ "$#" -ne 2 ]; then
		return 1
	fi
	local boot=$1 uuid=$2
	mkdir -p "$boot/extlinux"
	cat > "$boot/extlinux/extlinux.conf" <<EOF
DEFAULT keynux
PROMPT 0
TIMEOUT 0

LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=$uuid rw rootwait quiet loglevel=4 console=tty1
EOF
}

boot_install() {
	if [ "$#" -ne 3 ]; then
		return 1
	fi
	boot_install_dtbs "$1" "$2" "$3" &&
		boot_install_aliases "$2" "$3"
}
