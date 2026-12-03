#!/bin/sh
# 系统包拆分回归：组件包、元包依赖、镜像构建顺序与更新清单。
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PKGS="$ROOT/packages"
SYSTEM="$PKGS/keynux-system/PKGBUILD"

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); printf '  ok  %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf '  FAIL %s\n' "$1"; }
check() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1（期望 $3，实际 $2）"; fi; }

for pkg in keynux-network keynux-services keynux-power keynux-swap \
		keynux-update keynux-devices; do
	check "包定义 $pkg" \
		"$(grep -c "^pkgname=$pkg$" "$PKGS/$pkg/PKGBUILD" || true)" "1"
	check "$pkg 替换旧系统包" \
		"$(grep -c "replaces=('keynux-system<0.4.0-4')" "$PKGS/$pkg/PKGBUILD" || true)" "1"
done
check "包定义 keynux-boot" \
	"$(grep -c '^pkgname=keynux-boot$' "$PKGS/keynux-boot/PKGBUILD" || true)" "1"
check "包定义 keynux-cli" \
	"$(grep -c '^pkgname=keynux-cli$' "$PKGS/keynux-cli/PKGBUILD" || true)" "1"
check "更新包依赖启动包" \
	"$(grep -c "'keynux-boot'" "$PKGS/keynux-update/PKGBUILD" || true)" "1"

DEPENDS=$(sed -n '/^depends=(/,/)$/p' "$SYSTEM")
check "元包依赖启动包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-boot'" || true)" "1"
check "元包依赖网络包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-network'" || true)" "1"
check "元包依赖服务包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-services'" || true)" "1"
check "元包依赖电源包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-power'" || true)" "1"
check "元包依赖交换包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-swap'" || true)" "1"
check "元包依赖更新包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-update'" || true)" "1"
check "元包依赖机型包" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-devices'" || true)" "1"
check "元包依赖产品入口" "$(printf '%s\n' "$DEPENDS" | grep -c "'keynux-cli'" || true)" "1"
check "元包不再安装网络文件" "$(grep -c 'data/network/keynux-net' "$SYSTEM" || true)" "0"
check "元包不再安装交换文件" "$(grep -c 'data/swap/keynux-swap' "$SYSTEM" || true)" "0"
check "元包不含旧安装脚本" "$([ -e "$PKGS/keynux-system/keynux-system.install" ] && echo yes || echo no)" "no"

check "网络包安装 iwd 前端" "$(grep -c 'data/network/keynux-net"' "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包安装 Tailscale 命令" "$(grep -c 'data/network/keynux-tailnet"' "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包安装 Tailscale 桌面项" "$(grep -c 'keynux-tailnet.desktop' "$PKGS/keynux-network/PKGBUILD" || true)" "2"
check "网络包将 Tailscale 列为可选依赖" "$(grep -c "'tailscale: 异地组网（Tailscale）'" "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包安装 EasyTier 命令" "$(grep -c 'data/network/keynux-easytier"' "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包安装 EasyTier 桌面项" "$(grep -c 'keynux-easytier.desktop' "$PKGS/keynux-network/PKGBUILD" || true)" "2"
check "网络包安装 EasyTier 服务单元" "$(grep -c 'data/network/easytier.service' "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包使用系统级服务覆盖" "$(grep -c 'etc/systemd/system/easytier.service' "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包将 EasyTier 列为可选依赖" "$(grep -c "'easytier: 异地组网（EasyTier）'" "$PKGS/keynux-network/PKGBUILD" || true)" "1"
check "网络包不再依赖 BlueZ" "$(grep -c "'bluez'" "$PKGS/keynux-network/PKGBUILD" || true)" "0"
check "网络包不再安装蓝牙前端" "$(grep -c 'keynux-bt' "$PKGS/keynux-network/PKGBUILD" || true)" "0"
check "蓝牙包名称" "$(grep -c '^pkgname=bluez-keynux$' "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙包安装前端" "$(grep -c 'data/network/keynux-bt' "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙包安装控制器配置" "$(grep -c 'bluetooth-main.conf' "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙包安装服务覆盖" "$(grep -c '20-keynux-config.conf' "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙包启用服务" "$(grep -c 'multi-user.target.wants/bluetooth.service' "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙包声明 BlueZ 依赖" "$(grep -c "depends=('bluez' 'bluez-utils'" "$PKGS/bluez-keynux/PKGBUILD" || true)" "1"
check "蓝牙归入增强功能" "$(grep -c '^category=增强$' "$ROOT/data/apps/bluetooth.app" || true)" "1"
check "蓝牙应用使用本地仓库包" "$(grep -c '^package=bluez-keynux$' "$ROOT/data/apps/bluetooth.app" || true)" "1"
check "蓝牙显示名称为蓝牙" "$(grep -c '^name=蓝牙$' "$ROOT/data/apps/bluetooth.app" || true)" "1"
check "蓝牙使用显式顺序" "$(grep -c '^order=40$' "$ROOT/data/apps/bluetooth.app" || true)" "1"
check "服务登记表包含蓝牙" "$(grep -c '^bluetooth|蓝牙|bluetooth.service|bluez-keynux|' "$ROOT/data/network/services.conf" || true)" "1"
check "Samba 包名称" "$(grep -c '^pkgname=samba-keynux$' "$PKGS/samba-keynux/PKGBUILD" || true)" "1"
check "Samba 包安装共享配置" "$(grep -c 'data/services/smb.conf' "$PKGS/samba-keynux/PKGBUILD" || true)" "1"
check "Samba 应用使用本地仓库包" "$(grep -c '^package=samba-keynux$' "$ROOT/data/apps/samba.app" || true)" "1"
check "服务登记表使用 smb.service" "$(grep -c '^samba|Samba|smb.service|samba-keynux|' "$ROOT/data/network/services.conf" || true)" "1"
check "VNC 包名称" "$(grep -c '^pkgname=wayvnc-keynux$' "$PKGS/wayvnc-keynux/PKGBUILD" || true)" "1"
check "VNC 包安装服务单元" "$(grep -c 'data/services/wayvnc.service' "$PKGS/wayvnc-keynux/PKGBUILD" || true)" "1"
check "VNC 应用使用本地仓库包" "$(grep -c '^package=wayvnc-keynux$' "$ROOT/data/apps/vnc.app" || true)" "1"
check "服务登记表使用 VNC 集成包" "$(grep -c '^vnc|VNC|wayvnc.service|wayvnc-keynux|' "$ROOT/data/network/services.conf" || true)" "1"
check "DLNA 包名称" "$(grep -c '^pkgname=minidlna-keynux$' "$PKGS/minidlna-keynux/PKGBUILD" || true)" "1"
check "DLNA 包安装共享配置" "$(grep -c 'data/services/minidlna.conf' "$PKGS/minidlna-keynux/PKGBUILD" || true)" "1"
check "DLNA 包安装服务覆盖" "$(grep -c '10-keynux-config.conf' "$PKGS/minidlna-keynux/PKGBUILD" || true)" "1"
check "DLNA 应用使用本地仓库包" "$(grep -c '^package=minidlna-keynux$' "$ROOT/data/apps/dlna.app" || true)" "1"
check "服务登记表使用 DLNA 集成包" "$(grep -c '^dlna|DLNA|minidlna.service|minidlna-keynux|' "$ROOT/data/network/services.conf" || true)" "1"
check "元包不再依赖 Tailscale" "$(grep -c "'tailscale'" "$PKGS/keynux-meta/PKGBUILD" || true)" "0"
check "元包不再依赖 EasyTier" "$(grep -c "'easytier'" "$PKGS/keynux-meta/PKGBUILD" || true)" "0"
check "镜像基础安装不含可选功能" "$(grep -c 'moonlight-qt qt6-wayland tailscale easytier' "$ROOT/image/build-image.sh" || true)" "0"
check "镜像基础安装不含 BlueZ" "$(grep -c 'iwd bluez' "$ROOT/image/build-image.sh" || true)" "0"
check "镜像不启用蓝牙服务" "$(grep -cE 'systemctl enable.*bluetooth|add-wants.*bluetooth' "$ROOT/image/build-image.sh" || true)" "0"
check "镜像构建清理可选功能" "$(grep -c 'remove_optional_features' "$ROOT/image/build-image.sh" || true)" "2"
check "Tailscale 归入增强功能" "$(grep -c '^category=增强$' "$ROOT/data/apps/tailnet.app" || true)" "1"
check "EasyTier 归入增强功能" "$(grep -c '^category=增强$' "$ROOT/data/apps/easytier.app" || true)" "1"
check "Moonlight 归入增强功能" "$(grep -c '^category=增强$' "$ROOT/data/apps/moonlight.app" || true)" "1"
check "增强功能使用显式顺序" "$(grep -c '^order=' "$ROOT/data/apps/moonlight.app" || true)" "1"
check "PortMaster 归入游戏" "$(grep -c '^category=游戏$' "$ROOT/data/apps/portmaster.app" || true)" "1"
check "OldBits Hub 归入游戏" "$(grep -c '^category=游戏$' "$ROOT/data/apps/oldbits-hub.app" || true)" "1"
check "游戏移植使用显式顺序" "$(grep -c '^order=' "$ROOT/data/apps/portmaster.app" || true)" "1"
check "PortMaster 包安装下载器" "$(grep -c 'portmaster-install.py' "$PKGS/portmaster/PKGBUILD" || true)" "2"
check "PortMaster 包声明运行依赖" "$(grep -c 'sdl2_image' "$PKGS/portmaster/PKGBUILD" || true)" "1"
check "OldBits 包安装下载器" "$(grep -c 'oldbits-install.py' "$PKGS/oldbits-hub/PKGBUILD" || true)" "2"
check "镜像将按需组件放入本地仓库" "$(grep -c 'for pkg in portmaster oldbits-hub bluez-keynux samba-keynux wayvnc-keynux minidlna-keynux retroarch-keynux' "$ROOT/image/build-image.sh" || true)" "1"
check "镜像清理文件共享运行状态" "$(grep -c 'var/lib/samba' "$ROOT/image/build-image.sh" || true)" "1"
check "镜像清理媒体共享配置" "$(grep -c 'etc/keynux/minidlna.conf' "$ROOT/image/build-image.sh" || true)" "1"
check "RetroArch 包名称" "$(grep -c '^pkgname=retroarch-keynux$' "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 包声明前端依赖" "$(grep -c "'retroarch'" "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 包声明核心依赖" "$(grep -c 'libretro-nestopia' "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 包自带核心信息" "$(grep -c 'install -m644 "/usr/share/libretro/info' "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 包替代核心信息包" "$(grep -c '^provides=.*libretro-core-info' "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 声明核心信息冲突" "$(grep -c '^conflicts=.*libretro-core-info' "$PKGS/retroarch-keynux/PKGBUILD" || true)" "1"
check "RetroArch 应用使用集成包" "$(grep -c '^package=retroarch-keynux$' "$ROOT/data/apps/retroarch.app" || true)" "1"
check "RetroArch 归入游戏" "$(grep -c '^category=游戏$' "$ROOT/data/apps/retroarch.app" || true)" "1"
check "RetroArch 使用显式顺序" "$(grep -c '^order=30$' "$ROOT/data/apps/retroarch.app" || true)" "1"
check "街机使用 MAME 核心" "$(grep -c 'mame_libretro' "$ROOT/src/game/library.c" || true)" "1"
check "镜像清理模拟器核心" "$(grep -c 'usr/lib/libretro' "$ROOT/image/build-image.sh" || true)" "1"
check "镜像打包前安装核心信息" "$(grep -c 'pacman -S --noconfirm --needed libretro-core-info' "$ROOT/image/build-image.sh" || true)" "1"
check "镜像打包后卸载核心信息" "$(grep -c 'pacman -Rns --noconfirm libretro-core-info' "$ROOT/image/build-image.sh" || true)" "1"
check "镜像按名称判断可选包" "$(grep -c '^  local installed$' "$ROOT/image/build-image.sh" || true)" "1"
check "服务包安装服务命令" "$(grep -c 'data/network/keynux-service' "$PKGS/keynux-services/PKGBUILD" || true)" "1"
check "电源包安装 logind 配置" "$(grep -c 'data/power/10-keynux-logind.conf' "$PKGS/keynux-power/PKGBUILD" || true)" "1"
check "交换包安装交换脚本" "$(grep -c 'data/swap/keynux-swap"' "$PKGS/keynux-swap/PKGBUILD" || true)" "1"
check "更新包安装更新命令" "$(grep -c 'data/update/keynux-update' "$PKGS/keynux-update/PKGBUILD" || true)" "1"
check "启动包安装事务命令" "$(grep -c 'data/boot/keynux-boot' "$PKGS/keynux-boot/PKGBUILD" || true)" "2"
check "启动包安装字段库" "$(grep -c 'data/boot/device-profile.sh' "$PKGS/keynux-boot/PKGBUILD" || true)" "1"
check "启动包安装恢复单元" "$(grep -c 'keynux-boot-recover.service' "$PKGS/keynux-boot/PKGBUILD" || true)" "2"
check "机型包安装设备描述" "$(grep -c 'data/devices' "$PKGS/keynux-devices/PKGBUILD" || true)" "1"
check "机型包安装平台描述" "$(grep -c 'data/platforms' "$PKGS/keynux-devices/PKGBUILD" || true)" "1"
check "产品入口安装主命令" "$(grep -c 'data/cli/keynux"' "$PKGS/keynux-cli/PKGBUILD" || true)" "1"
check "产品入口安装公共层" "$(grep -c 'data/cli/lib/common.sh' "$PKGS/keynux-cli/PKGBUILD" || true)" "1"
check "产品入口安装状态层" "$(grep -c 'data/cli/lib/status.sh' "$PKGS/keynux-cli/PKGBUILD" || true)" "1"
check "产品入口安装诊断层" "$(grep -c 'data/cli/lib/doctor.sh' "$PKGS/keynux-cli/PKGBUILD" || true)" "1"
check "产品入口安装桌面项" "$(grep -c 'keynux.desktop' "$PKGS/keynux-cli/PKGBUILD" || true)" "2"
check "启动包依赖机型包" \
	"$(grep -c "depends=('coreutils' 'util-linux' 'keynux-devices')" "$PKGS/keynux-boot/PKGBUILD" || true)" "1"

check "镜像构建顺序" \
	"$(grep -c 'keynux-devices keynux-boot keynux-network keynux-services keynux-power keynux-swap keynux-update keynux-cli keynux-system' "$ROOT/image/build-image.sh" || true)" "1"
check "元包登记启动包" \
	"$(grep -c "'keynux-boot'" "$SYSTEM" || true)" "2"
check "元包登记产品入口" \
	"$(grep -c "'keynux-cli'" "$SYSTEM" || true)" "2"
check "更新清单包含网络包" \
	"$(grep -c '^package = keynux-network ' "$ROOT/data/update/manifest.example" || true)" "1"
check "更新清单包含启动包" \
	"$(grep -c '^package = keynux-boot ' "$ROOT/data/update/manifest.example" || true)" "1"
check "更新清单包含元包" \
	"$(grep -c '^package = keynux-system ' "$ROOT/data/update/manifest.example" || true)" "1"
check "更新清单包含产品入口" \
	"$(grep -c '^package = keynux-cli ' "$ROOT/data/update/manifest.example" || true)" "1"
check "状态查询包含网络包" \
	"$(grep -c 'keynux-network' "$ROOT/data/update/keynux-update" || true)" "1"
check "状态查询包含启动包" \
	"$(grep -c 'keynux-boot' "$ROOT/data/update/keynux-update" || true)" "2"
check "状态查询包含产品入口" \
	"$(grep -c 'keynux-cli' "$ROOT/data/update/keynux-update" || true)" "1"

printf '\n通过 %d 项，失败 %d 项\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
