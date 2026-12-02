#!/bin/bash
# 平台机型启动分区：收集 DTB、建立常见 U-Boot 文件名别名并写入 extlinux 配置。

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
			'' | */* | .. | .)
				log "警告: 非法的平台设备树目录 $vendor"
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
			mkdir -p "$boot/dtbs/$vendor"
			if [ "$source" != "$boot/dtbs/$vendor/$name" ]; then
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
		case "$vendor" in
			'' | */* | .. | .)
				log "警告: 非法的平台设备树目录 $vendor"
				rm -f "$list"
				return 1
				;;
		esac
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
			cp -f "$source" "$boot/dtbs/$vendor/$boot_name" || {
				rm -f "$list"
				return 1
			}
		done
	done < "$list"
	rm -f "$list"
}

boot_write_extlinux() {
	if [ "$#" -ne 3 ]; then
		return 1
	fi
	local boot=$1 uuid=$2 console=$3
	[ -n "$uuid" ] && [ -n "$console" ] || return 1
	mkdir -p "$boot/extlinux"
	cat > "$boot/extlinux/extlinux.conf" <<EOF
DEFAULT keynux
PROMPT 0
TIMEOUT 0

LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=$uuid rw rootwait quiet loglevel=4 console=$console
EOF
}

boot_write_fstab() {
	if [ "$#" -ne 2 ] || [ ! -d "$1" ]; then
		return 1
	fi
	local root=$1 label=$2
	[ -n "$label" ] || return 1
	install -d "$root/etc"
	cat > "$root/etc/fstab" <<EOF
# 启动分区由 U-Boot 读取，运行时挂载到 /boot 以支持内核、DTB 与 extlinux 的事务化更新。
LABEL=$label /boot vfat defaults,noatime,umask=0022,nofail,x-systemd.device-timeout=5s 0 2
EOF
}

boot_verify() {
	if [ "$#" -ne 2 ] || [ ! -d "$1" ] || [ ! -d "$2" ]; then
		return 1
	fi
	local boot=$1 directory=$2 conf profile vendor name alias list
	conf=$boot/extlinux/extlinux.conf
	[ -s "$boot/Image" ] || {
		log "启动分区缺少 Image"
		return 1
	}
	[ -f "$conf" ] || {
		log "启动分区缺少 extlinux.conf"
		return 1
	}
	grep -Eq '^[[:space:]]*LINUX[[:space:]]+/Image[[:space:]]*$' "$conf" || {
		log "extlinux 缺少 LINUX /Image"
		return 1
	}
	grep -Eq '^[[:space:]]*FDTDIR[[:space:]]+/dtbs[[:space:]]*$' "$conf" || {
		log "extlinux 缺少 FDTDIR /dtbs"
		return 1
	}
	grep -Eq '^[[:space:]]*APPEND[[:space:]].*root=PARTUUID=' "$conf" || {
		log "extlinux 缺少根分区参数"
		return 1
	}
	list=$(mktemp) || return 1
	if ! profile_paths "$directory" > "$list"; then
		rm -f "$list"
		return 1
	fi
	[ -s "$list" ] || {
		log "没有可校验的机型描述"
		rm -f "$list"
		return 1
	}
	while IFS= read -r profile; do
		vendor=$(profile_vendor "$profile") || vendor=
		case "$vendor" in
			'' | */* | .. | .)
				log "无法解析平台设备树目录"
				rm -f "$list"
				return 1
				;;
		esac
		for name in $(profile_dtbs "$profile"); do
			[ -f "$boot/dtbs/$name" ] || {
				log "启动分区缺少设备树 $name"
				rm -f "$list"
				return 1
			}
			[ -f "$boot/dtbs/$vendor/$name" ] || {
				log "启动分区缺少厂商设备树 $vendor/$name"
				rm -f "$list"
				return 1
			}
		done
		for alias in $(profile_aliases "$profile"); do
			[ -f "$boot/dtbs/$alias" ] || {
				log "启动分区缺少设备树别名 $alias"
				rm -f "$list"
				return 1
			}
			[ -f "$boot/dtbs/$vendor/$alias" ] || {
				log "启动分区缺少厂商别名 $vendor/$alias"
				rm -f "$list"
				return 1
			}
		done
	done < "$list"
	rm -f "$list"
}

boot_install() {
	if [ "$#" -ne 3 ]; then
		return 1
	fi
	boot_install_dtbs "$1" "$2" "$3" &&
		boot_install_aliases "$2" "$3"
}
