#!/bin/bash
# Keynux 镜像构建：按平台描述产出一组机型的统一镜像。
#
# 运行环境：Arch Linux aarch64（推荐），或 x86_64 + binfmt/qemu-user-static。
# 依赖：base-devel、arch-install-scripts、qemu-user-static（跨架构时）、dosfstools、
#       e2fsprogs、util-linux、curl。
#
# 平台描述放在 data/platforms/*.conf，机型描述放在 data/devices/*.conf。
# 平台决定架构、根文件系统、内核包、启动分区几何与引导链偏移；机型决定
# DTB、别名、面板和输入参数。默认只构建一个平台，构建设备必须属于该平台。
#
# 关键变量：
#   PLATFORM=allwinner-h700        平台 id；只有一个平台时可省略
#   DEVICES=rg35xx-h,rg35xx-plus   只构建指定机型；为空时构建平台内全部机型
#   KEYNUX_SRC=仓库根目录
#   KEYNUX_UBOOT=u-boot-sunxi-with-spl.bin 的路径（可选，见 docs/04-build-and-flash.md）
#   KEYNUX_KERNEL_PKG=预编译内核包路径（可选，用于带 DE33/TCON/面板补丁的内核）
#   KEYNUX_WVKBD_PKG=预编译 wvkbd 包路径（可选，用于仓库缺少屏幕键盘包时）
#   SIZE_MB=8192  镜像容量
set -euo pipefail

KEYNUX_SRC=${KEYNUX_SRC:-$(cd "$(dirname "$0")/.." && pwd)}
. "$KEYNUX_SRC/image/device-profile.sh"
. "$KEYNUX_SRC/image/boot-files.sh"
WORK=${WORK:-$KEYNUX_SRC/build/image}
OUT=${OUT:-}
SIZE_MB=${SIZE_MB:-8192}
ROOT=$WORK/root
PROFILE_DIR=$KEYNUX_SRC/data/devices
PLATFORM_DIR=$KEYNUX_SRC/data/platforms
KEYNUX_PLATFORM_DIR=$PLATFORM_DIR
PLATFORM=${PLATFORM:-}
PLATFORM_FILE=

log() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m错误:\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "此操作需要 root 权限，用于 chroot 与 loop 设备"
command -v pacstrap >/dev/null || command -v pacman >/dev/null || die "pacman 或 arch-install-scripts 未安装"

profile_path() {
  printf '%s/%s.conf\n' "$PROFILE_DIR" "$1"
}

load_platform() {
  local platform_count platform_path profile
  if [ -z "$PLATFORM" ]; then
    if [ -n "${DEVICES:-}" ]; then
      profile=$(profile_path "${DEVICES%%,*}")
      [ -f "$profile" ] || die "机型描述文件缺失：$profile"
      PLATFORM=$(profile_platform "$profile") ||
        die "机型描述缺少 platform：$profile"
    else
      platform_count=$(platform_paths "$PLATFORM_DIR" | wc -l)
      [ "$platform_count" -eq 1 ] ||
        die "平台目录应只含一个平台描述，请用 PLATFORM 指定：$PLATFORM_DIR"
      platform_path=$(platform_paths "$PLATFORM_DIR" | head -1)
      PLATFORM=$(platform_value "$platform_path" id)
    fi
  fi
  case "$PLATFORM" in
    ''|*[!A-Za-z0-9._-]*) die "非法的平台 id：$PLATFORM" ;;
  esac
  PLATFORM_FILE=$PLATFORM_DIR/$PLATFORM.conf
  [ -f "$PLATFORM_FILE" ] || die "平台描述缺失：$PLATFORM_FILE"

  PLATFORM_NAME=$(platform_value "$PLATFORM_FILE" name) ||
    die "平台描述缺少 name：$PLATFORM_FILE"
  PLATFORM_ARCH=$(platform_value "$PLATFORM_FILE" arch) ||
    die "平台描述缺少 arch：$PLATFORM_FILE"
  PLATFORM_SOC=$(platform_value "$PLATFORM_FILE" soc) ||
    die "平台描述缺少 soc：$PLATFORM_FILE"
  PLATFORM_DTB_VENDOR=$(platform_value "$PLATFORM_FILE" dtb_vendor) ||
    die "平台描述缺少 dtb_vendor：$PLATFORM_FILE"
  PLATFORM_ROOTFS_URL=$(platform_value "$PLATFORM_FILE" rootfs_url) ||
    die "平台描述缺少 rootfs_url：$PLATFORM_FILE"
  PLATFORM_KERNEL_PACKAGES=$(platform_value "$PLATFORM_FILE" kernel_packages) ||
    die "平台描述缺少 kernel_packages：$PLATFORM_FILE"
  PLATFORM_KERNEL_FALLBACK=$(platform_value "$PLATFORM_FILE" kernel_fallback_package) ||
    die "平台描述缺少 kernel_fallback_package：$PLATFORM_FILE"
  [ -n "$PLATFORM_KERNEL_FALLBACK" ] ||
    die "平台 kernel_fallback_package 为空：$PLATFORM_FILE"
  PLATFORM_BOOT_OFFSET_MIB=$(platform_value "$PLATFORM_FILE" boot_offset_mib) ||
    die "平台描述缺少 boot_offset_mib：$PLATFORM_FILE"
  PLATFORM_BOOT_SIZE_MIB=$(platform_value "$PLATFORM_FILE" boot_size_mib) ||
    die "平台描述缺少 boot_size_mib：$PLATFORM_FILE"
  PLATFORM_BOOT_LABEL=$(platform_value "$PLATFORM_FILE" boot_label) ||
    die "平台描述缺少 boot_label：$PLATFORM_FILE"
  PLATFORM_ROOT_LABEL=$(platform_value "$PLATFORM_FILE" root_label) ||
    die "平台描述缺少 root_label：$PLATFORM_FILE"
  PLATFORM_BOOT_CONSOLE=$(platform_value "$PLATFORM_FILE" boot_console) ||
    die "平台描述缺少 boot_console：$PLATFORM_FILE"
  PLATFORM_UBOOT_SEEK_KIB=$(platform_value "$PLATFORM_FILE" uboot_seek_kib) ||
    die "平台描述缺少 uboot_seek_kib：$PLATFORM_FILE"

  case "$PLATFORM_BOOT_OFFSET_MIB" in
    ''|*[!0-9]*) die "boot_offset_mib 不是整数：$PLATFORM_FILE" ;;
  esac
  case "$PLATFORM_BOOT_SIZE_MIB" in
    ''|*[!0-9]*) die "boot_size_mib 不是整数：$PLATFORM_FILE" ;;
  esac
  case "$PLATFORM_UBOOT_SEEK_KIB" in
    ''|*[!0-9]*) die "uboot_seek_kib 不是整数：$PLATFORM_FILE" ;;
  esac
  case "$SIZE_MB" in
    ''|*[!0-9]*) die "SIZE_MB 不是整数：$SIZE_MB" ;;
  esac
  [ "$PLATFORM_BOOT_OFFSET_MIB" -gt 0 ] ||
    die "boot_offset_mib 必须大于 0：$PLATFORM_FILE"
  [ "$((PLATFORM_BOOT_OFFSET_MIB + PLATFORM_BOOT_SIZE_MIB))" -le "$SIZE_MB" ] ||
    die "镜像容量 $SIZE_MB MiB 放不下启动分区：$PLATFORM_FILE"
  OUT=${OUT:-$KEYNUX_SRC/build/keynux-$PLATFORM.img}
  log "平台 $PLATFORM_NAME（$PLATFORM_ARCH / $PLATFORM_SOC）"
  log "启动分区 ${PLATFORM_BOOT_OFFSET_MIB}MiB + ${PLATFORM_BOOT_SIZE_MIB}MiB，卷标 $PLATFORM_BOOT_LABEL / $PLATFORM_ROOT_LABEL"
  log "输出 $OUT"
}

make_profiles() {
  PROFILES=()
  local id profile
  if [ -n "${DEVICES:-}" ]; then
    for id in ${DEVICES//,/ }; do
      profile=$(profile_path "$id")
      [ -f "$profile" ] || die "机型描述文件缺失 $profile"
      [ "$(profile_platform "$profile")" = "$PLATFORM" ] ||
        die "机型 $id 不属于平台 $PLATFORM"
      PROFILES+=("$profile")
    done
  else
    while IFS= read -r profile; do
      [ "$(profile_platform "$profile")" = "$PLATFORM" ] &&
        PROFILES+=("$profile")
    done < <(profile_paths "$PROFILE_DIR")
  fi
  [ "${#PROFILES[@]}" -gt 0 ] || die "平台 $PLATFORM 没有可用的机型描述：$PROFILE_DIR"

  local vendor
  local -A seen=()
  for profile in "${PROFILES[@]}"; do
    id=$(profile_value "$profile" id) || die "机型描述无法读取：$profile"
    [ -n "$id" ] || die "机型描述缺少 id：$profile"
    [ -z "${seen[$id]:-}" ] || die "机型 id 重复：$id"
    seen[$id]=1
    [ -n "$(profile_dtb "$profile" base)" ] ||
      die "机型描述缺少 dtb：$profile"
    [ -n "$(profile_platform "$profile")" ] ||
      die "机型描述缺少 platform：$profile"
    vendor=$(profile_vendor "$profile") ||
      die "平台缺少 dtb_vendor：$PLATFORM_FILE"
    [ "$vendor" = "$PLATFORM_DTB_VENDOR" ] ||
      die "平台设备树目录不一致：$vendor / $PLATFORM_DTB_VENDOR"
    [ -n "$(profile_aliases "$profile")" ] ||
      die "机型描述缺少 aliases：$profile"
  done
}

stage_profiles() {
  PROFILE_STAGE=$WORK/profiles
  rm -rf "$PROFILE_STAGE"
  mkdir -p "$PROFILE_STAGE"
  local profile
  for profile in "${PROFILES[@]}"; do
    cp "$profile" "$PROFILE_STAGE/$(basename "$profile")"
  done
}

prepare_rootfs() {
  mkdir -p "$WORK"
  if [ ! -x "$ROOT/usr/bin/pacman" ]; then
    local rootfs_url=${KEYNUX_ROOTFS_URL:-$PLATFORM_ROOTFS_URL}
    if [ ! -s "$WORK/rootfs.tar.gz" ]; then
      log "下载 $PLATFORM_NAME 根文件系统"
      curl -L --fail -o "$WORK/rootfs.tar.gz" "$rootfs_url"
    else
      log "复用已下载的根文件系统 $WORK/rootfs.tar.gz"
    fi
    mkdir -p "$ROOT"
    tar -xzf "$WORK/rootfs.tar.gz" -C "$ROOT"
  fi
}

mount_chroot() {
  mount --bind /dev "$ROOT/dev"
  mount -t proc proc "$ROOT/proc"
  mount -t sysfs sys "$ROOT/sys"
  # 复用旧根文件系统时 resolv.conf 可能是指向未挂载 /run 的符号链接，
  # bind mount 无法覆盖悬空链接，先替换成普通文件。
  if [ -L "$ROOT/etc/resolv.conf" ] || [ ! -f "$ROOT/etc/resolv.conf" ]; then
    rm -f "$ROOT/etc/resolv.conf"
    touch "$ROOT/etc/resolv.conf"
  fi
  printf 'nameserver 1.1.1.1\nnameserver 8.8.8.8\n' > "$WORK/resolv.conf"
  mount --bind "$WORK/resolv.conf" "$ROOT/etc/resolv.conf"
  trap 'umount -R "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" 2>/dev/null || true; umount "$ROOT/etc/resolv.conf" 2>/dev/null || true' EXIT
}

install_base() {
  if [ "${KEYNUX_SKIP_BASE_SYNC:-0}" = 1 ]; then
    log "复用已有根文件系统，跳过基础包安装"
    return 0
  fi
  log "安装基础系统与运行依赖"
  local kernel_pkgs
  read -r -a kernel_pkgs <<< "$PLATFORM_KERNEL_PACKAGES"
  [ "${#kernel_pkgs[@]}" -gt 0 ] ||
    die "平台 kernel_packages 为空：$PLATFORM_FILE"
  # 未提供 Keynux 内核包时安装平台回退内核，保证镜像具备可启动的 Image。
  # 复用已有根文件系统时，已安装的 linux-keynux 就是当前内核，不能再装
  # 回退包，否则两者会争夺 /boot/Image 与设备树路径。
  if [ -z "${KEYNUX_KERNEL_PKG:-}" ] &&
      ! arch-chroot "$ROOT" pacman -Q linux-keynux >/dev/null 2>&1; then
    kernel_pkgs+=("$PLATFORM_KERNEL_FALLBACK")
  fi
  # 新版 pacman 默认启用 Landlock 沙箱；aarch64 通过 qemu-user 运行时
  # 内核不提供 Landlock，会导致所有数据库同步失败。构建环境关闭沙箱，
  # 并取消下载用户切换，避免 chroot 内无法解析 alpm 用户。
  if [ -f "$ROOT/etc/pacman.conf" ]; then
    sed -i \
      -e 's/^DownloadUser/#DownloadUser/' \
      -e 's/^#DisableSandboxFilesystem/DisableSandboxFilesystem/' \
      -e 's/^#DisableSandboxSyscalls/DisableSandboxSyscalls/' \
      "$ROOT/etc/pacman.conf"
  fi
  arch-chroot "$ROOT" pacman -Syu --noconfirm --needed \
    base base-devel "${kernel_pkgs[@]}" \
    meson ninja git curl seatd xorg-xwayland foot \
    fcitx5 fcitx5-chinese-addons fcitx5-gtk fcitx5-qt \
    pipewire pipewire-pulse wireplumber iwd wireless-regdb \
    noto-fonts ttf-dejavu xcursor-themes sudo nano polkit openssh \
    dosfstools e2fsprogs util-linux scdoc cairo pango
  # 仓库缺少 wvkbd 时，允许直接安装预编译包；未提供时仍尝试仓库安装。
  if [ -n "${KEYNUX_WVKBD_PKG:-}" ]; then
    log "安装预编译屏幕键盘 $KEYNUX_WVKBD_PKG"
    install -Dm644 "$KEYNUX_WVKBD_PKG" "$ROOT/root/wvkbd.pkg.tar.zst"
    arch-chroot "$ROOT" pacman -U --noconfirm --overwrite /usr/bin/wvkbd-mobintl /root/wvkbd.pkg.tar.zst
    rm -f "$ROOT/root/wvkbd.pkg.tar.zst"
  elif arch-chroot "$ROOT" pacman -S --noconfirm --needed wvkbd; then
    log "已安装 wvkbd"
  else
    log "当前仓库没有 wvkbd，镜像跳过屏幕键盘"
  fi
}

remove_optional_features() {
  log "移除基础镜像中的可选功能"
  local package
  local installed
  local present=()
  installed=$(arch-chroot "$ROOT" pacman -Qq)
  for package in moonlight-qt tailscale easytier easytier-core easytier-cli \
      portmaster oldbits-hub bluez-keynux bluez bluez-utils \
      samba samba-keynux wayvnc wayvnc-keynux minidlna minidlna-keynux \
      retroarch retroarch-keynux libretro-core-info libretro-nestopia libretro-snes9x \
      libretro-gambatte libretro-mgba libretro-genesis-plus-gx libretro-pcsx-rearmed \
      libretro-mupen64plus-next libretro-beetle-pce libretro-mame \
      retroarch-assets-xmb retroarch-assets-ozone retroarch-assets-glui; do
    if [[ $'\n'"$installed"$'\n' == *$'\n'"$package"$'\n'* ]]; then
      present+=("$package")
    fi
  done
  if [ "${#present[@]}" -gt 0 ]; then
    # 先按依赖关系卸载，清掉测试或旧镜像留下的 SDL、Python 等可选依赖；
    # 若旧 rootfs 存在反向依赖，再退回忽略依赖卸载。
    if ! arch-chroot "$ROOT" pacman -Rns --noconfirm "${present[@]}"; then
      arch-chroot "$ROOT" pacman -Rdd --noconfirm "${present[@]}"
    fi
  fi
  # 构建根文件系统不应携带用户按需下载的游戏移植运行库。
  if [ -d "$ROOT/roms" ] && [ ! -L "$ROOT/roms" ]; then
    rm -rf "$ROOT/roms/ports/PortMaster" "$ROOT/roms/ports/oldbits-hub"
    rm -f "$ROOT/roms/ports/OldBits Hub.sh"
    rm -rf "$ROOT/roms/oldbits"
    rm -f "$ROOT/roms/ports/gamelist.xml" \
      "$ROOT/roms/ports/images/OldBits Hub-image.png"
    rmdir "$ROOT/roms/ports/images" "$ROOT/roms/ports/autoinstall" \
      "$ROOT/roms/ports" 2>/dev/null || true
  fi
  # 可选功能安装时带入、且不被基础系统依赖的 SDL 运行库。
  local dependency
  for dependency in sdl2_image sdl2_ttf sdl2_mixer; do
    if arch-chroot "$ROOT" pacman -Q "$dependency" >/dev/null 2>&1; then
      arch-chroot "$ROOT" pacman -Rns --noconfirm "$dependency" ||
        log "保留被其他包依赖的 $dependency"
    fi
  done
  # 蓝牙组件按需安装；复用旧 rootfs 时清理配置、配对状态与服务启用链接。
  rm -rf "$ROOT/var/lib/bluetooth"
  rm -f "$ROOT/etc/bluetooth/keynux-main.conf"
  rmdir "$ROOT/etc/bluetooth" 2>/dev/null || true
  rm -f "$ROOT/etc/systemd/system/bluetooth.service.d/10-keynux-no-condition.conf" \
    "$ROOT/etc/systemd/system/bluetooth.service.d/20-keynux-config.conf"
  rmdir "$ROOT/etc/systemd/system/bluetooth.service.d" 2>/dev/null || true
  rm -f "$ROOT/etc/modules-load.d/uhid.conf"
  rm -f "$ROOT/etc/systemd/system/multi-user.target.wants/bluetooth.service"
  # 文件共享、远程桌面与媒体共享按需安装；复用旧 rootfs 时清理配置与运行状态。
  rm -f "$ROOT/etc/samba/smb.conf"
  rm -rf "$ROOT/var/lib/samba" "$ROOT/var/cache/samba" "$ROOT/var/log/samba"
  rm -f "$ROOT/etc/keynux/minidlna.conf"
  rm -f "$ROOT/etc/systemd/system/minidlna.service.d/10-keynux-config.conf"
  rmdir "$ROOT/etc/systemd/system/minidlna.service.d" 2>/dev/null || true
  rm -rf "$ROOT/var/cache/minidlna" "$ROOT/var/lib/minidlna"
  rm -f "$ROOT/usr/lib/systemd/system/wayvnc.service"
  rm -f "$ROOT/etc/systemd/system/multi-user.target.wants/smb.service" \
    "$ROOT/etc/systemd/system/multi-user.target.wants/wayvnc.service" \
    "$ROOT/etc/systemd/system/multi-user.target.wants/minidlna.service"
  # RetroArch 与模拟器核心按需安装；复用旧 rootfs 时清理前端、核心、资产与用户配置。
  rm -rf "$ROOT/usr/lib/libretro" "$ROOT/usr/share/libretro" "$ROOT/usr/share/retroarch"
  rm -f "$ROOT/etc/retroarch.cfg" \
    "$ROOT/usr/share/applications/com.libretro.RetroArch.desktop" \
    "$ROOT/usr/share/keynux/retroarch-cores"
  rm -rf "$ROOT/home/keynux/.config/retroarch"
  # 复用旧根文件系统时清除上一轮会话日志、崩溃转储与缓存。
  rm -rf "$ROOT/home/keynux/.local/state/keynux" \
    "$ROOT/home/keynux/.cache/keynux" \
    "$ROOT/home/keynux/.local/share/keynux"
}

create_user() {
  log "创建 keynux 用户"
  arch-chroot "$ROOT" bash -c '
    id keynux >/dev/null 2>&1 || useradd -m -G wheel,video,input,render -s /bin/bash keynux
    echo "keynux:keynux" | chpasswd
    echo "%wheel ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/10-keynux
    chmod 440 /etc/sudoers.d/10-keynux
  '
}

build_packages() {
  log "在 chroot 内构建 Keynux 包"
  mkdir -p "$ROOT/home/keynux/keynux"
  rm -rf "$ROOT/home/keynux/keynux/packages"
  cp -a "$KEYNUX_SRC"/{src,include,third_party,data,packages,meson.build} "$ROOT/home/keynux/keynux/"
  cat > "$ROOT/home/keynux/keynux/build.sh" <<'INNER'
set -euo pipefail
export KEYNUX_SRC=/home/keynux/keynux
chown -R keynux:keynux /home/keynux/keynux
cd /home/keynux/keynux/packages
rm -rf /var/lib/keynux/repo
install -d /var/lib/keynux/repo
for pkg in wlroots-0.20 wvkbd keynux-wm keynux-session keynux-devices keynux-boot keynux-network keynux-services keynux-power keynux-swap keynux-update keynux-cli keynux-system keynux-pkg keynux-panel-firmware keynux-meta; do
  if [ "${KEYNUX_SKIP_INSTALLED:-0}" = 1 ] && pacman -Q "$pkg" >/dev/null 2>&1; then
    echo "已安装 $pkg，跳过"
    continue
  fi
  # 复用旧根文件系统时，wvkbd 已经由上一版镜像安装，不再重新下载源码。
  if [ "$pkg" = wvkbd ] && pacman -Q wvkbd >/dev/null 2>&1; then
    echo "已安装 wvkbd，跳过"
    continue
  fi
  # wlroots 版本未变化，复用旧根文件系统时直接使用已安装包。
  if [ "$pkg" = wlroots-0.20 ] && pacman -Q wlroots-0.20 >/dev/null 2>&1; then
    echo "已安装 wlroots-0.20，跳过"
    continue
  fi
  rm -f "$pkg"/"$pkg"-*.pkg.tar.*
  su keynux -c "cd $pkg && KEYNUX_SRC=/home/keynux/keynux makepkg -f --noconfirm"
  package_file=$(ls -1 "$pkg"/"$pkg"-*.pkg.tar.* 2>/dev/null | grep -v '\.sig$' | head -n1)
  pacman -U --noconfirm "$package_file"
done
if [ "${KEYNUX_SKIP_OPTIONAL:-0}" = 1 ]; then
  echo "跳过可选功能包构建"
  exit 0
fi
# 可选功能只进入本地仓库，不安装进基础镜像；应用管理安装时再由 pacman 取包。
# RetroArch 元包在打包时复制八个核心信息文件，构建期临时安装 libretro-core-info。
pacman -S --noconfirm --needed libretro-core-info
for pkg in portmaster oldbits-hub bluez-keynux samba-keynux wayvnc-keynux minidlna-keynux retroarch-keynux; do
  rm -f "$pkg"/"$pkg"-*.pkg.tar.*
  # 可选功能的依赖不在基础镜像内；只打包，由应用管理安装时解析依赖。
  su keynux -c "cd $pkg && KEYNUX_SRC=/home/keynux/keynux makepkg -fd --noconfirm"
  package_file=$(ls -1 "$pkg"/"$pkg"-*.pkg.tar.* 2>/dev/null | grep -v '\.sig$' | head -n1)
  [ -n "$package_file" ] || { echo "未生成 $pkg 包" >&2; exit 1; }
  install -m644 "$package_file" "/var/lib/keynux/repo/${package_file##*/}"
  repo-add /var/lib/keynux/repo/keynux.db.tar.gz \
    "/var/lib/keynux/repo/${package_file##*/}"
done
# 核心信息已进入元包，基础镜像不保留 libretro-core-info，避免与 PS1 核心文件冲突。
pacman -Rns --noconfirm libretro-core-info
INNER
  arch-chroot "$ROOT" env KEYNUX_SKIP_INSTALLED="${KEYNUX_SKIP_INSTALLED:-0}" \
    KEYNUX_SKIP_OPTIONAL="${KEYNUX_SKIP_OPTIONAL:-0}" bash /home/keynux/keynux/build.sh
}

install_kernel_package() {
  if [ -n "${KEYNUX_KERNEL_PKG:-}" ]; then
    log "安装预编译内核 $KEYNUX_KERNEL_PKG"
    install -Dm644 "$KEYNUX_KERNEL_PKG" "$ROOT/root/kernel.pkg.tar.zst"
    arch-chroot "$ROOT" pacman -U --noconfirm /root/kernel.pkg.tar.zst
  fi
}

configure_system() {
  log "写入 $PLATFORM_NAME 系统配置（${#PROFILES[@]} 个机型）"
  # 机型描述由 keynux-devices 安装到 /usr/share；清理旧版单机型固定值。
  rm -rf "$ROOT/etc/keynux/devices"
  rm -f "$ROOT/etc/keynux/device"
  install -d "$ROOT/etc/keynux"
  local profile id
  for profile in "${PROFILES[@]}"; do
    id=$(profile_value "$profile" id)
    [ -f "$ROOT/usr/share/keynux/devices/$id.conf" ] ||
      die "keynux-devices 未安装机型描述：$id"
  done
  [ -f "$ROOT/usr/share/keynux/platforms/$PLATFORM.conf" ] ||
    die "keynux-devices 未安装平台描述：$PLATFORM"
  printf '%s\n' "$PLATFORM" > "$ROOT/etc/keynux/platform"
  install -Dm644 "$KEYNUX_SRC/build/fonts/KeynuxSans.otf" \
    "$ROOT/usr/share/fonts/keynux/KeynuxSans.otf"
  install -Dm644 "$KEYNUX_SRC/data/session/99-keynux-fonts.conf" \
    "$ROOT/etc/fonts/conf.d/99-keynux-fonts.conf"
  # /boot 的 fstab 在分区创建后写入，使用 p1 的 PARTUUID，避免卷标
  # 尚未被 udev 建立时启动挂载超时。
  # 可选功能放在本地仓库，应用管理按需安装，基础镜像不预装。
  if ! grep -q '^\[keynux\]$' "$ROOT/etc/pacman.conf"; then
    cat >> "$ROOT/etc/pacman.conf" <<'EOF'

[keynux]
SigLevel = Optional TrustAll
Server = file:///var/lib/keynux/repo
EOF
  fi
  arch-chroot "$ROOT" env KEYNUX_SKIP_BASE_SYNC="${KEYNUX_SKIP_BASE_SYNC:-0}" bash -c "
    if [ \"\$KEYNUX_SKIP_BASE_SYNC\" != 1 ]; then
      pacman -Sy --noconfirm
    fi
    ln -sf /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
    sed -i 's/^#zh_CN.UTF-8 UTF-8/zh_CN.UTF-8 UTF-8/' /etc/locale.gen
    sed -i 's/^#en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen
    locale-gen
    printf 'LANG=zh_CN.UTF-8\\n' > /etc/locale.conf
    hwclock --systohc || true
    echo keynux > /etc/hostname
    printf '127.0.0.1 localhost\n::1 localhost\n127.0.1.1 keynux\n' > /etc/hosts
    systemctl enable seatd iwd systemd-timesyncd systemd-resolved keynux-pkgd keynux-swap keynux-boot-recover
    ln -sf /run/systemd/resolve/stub-resolv.conf /etc/resolv.conf
    systemctl disable getty@${PLATFORM_BOOT_CONSOLE}.service || true
    systemctl enable keynux.service
    fc-cache -f
    if compgen -G '/etc/mkinitcpio.d/*.preset' >/dev/null; then
      mkinitcpio -P
    else
      echo '未安装 mkinitcpio preset，内核直接挂载根分区'
    fi
  "
}

image_cleanup() {
  set +e
  mountpoint -q "$WORK/mnt/boot" && umount "$WORK/mnt/boot"
  mountpoint -q "$WORK/mnt" && umount "$WORK/mnt"
  [ -n "${IMAGE_LOOP:-}" ] && losetup -d "$IMAGE_LOOP"
}

make_image() {
  log "创建 ${SIZE_MB}MiB 的 $PLATFORM_NAME 磁盘镜像"
  trap image_cleanup EXIT
  mkdir -p "$(dirname "$OUT")"
  rm -f "$OUT"
  truncate -s "${SIZE_MB}M" "$OUT"
  # 引导链偏移与启动分区几何由平台描述决定。
  {
    printf 'label: dos\n'
    printf 'start=%sMiB, size=%sMiB, type=c, bootable\n' \
      "$PLATFORM_BOOT_OFFSET_MIB" "$PLATFORM_BOOT_SIZE_MIB"
    printf 'start=%sMiB, type=83\n' \
      "$((PLATFORM_BOOT_OFFSET_MIB + PLATFORM_BOOT_SIZE_MIB))"
  } | sfdisk "$OUT"
  LOOP=$(losetup -Pf --show "$OUT")
  IMAGE_LOOP=$LOOP
  mkfs.vfat -F 32 -n "$PLATFORM_BOOT_LABEL" "${LOOP}p1" >/dev/null
  mkfs.ext4 -q -L "$PLATFORM_ROOT_LABEL" "${LOOP}p2"
  mkdir -p "$WORK/mnt"
  mount "${LOOP}p2" "$WORK/mnt"
  mkdir -p "$WORK/mnt/boot"
  mount "${LOOP}p1" "$WORK/mnt/boot"

  log "复制根文件系统"
  cp -a "$ROOT/." "$WORK/mnt/"

  ROOT_UUID=$(blkid -s PARTUUID -o value "${LOOP}p2")
  BOOT_UUID=$(blkid -s PARTUUID -o value "${LOOP}p1")
  [ -n "$ROOT_UUID" ] || die "无法读取根分区 PARTUUID"
  [ -n "$BOOT_UUID" ] || die "无法读取启动分区 PARTUUID"
  log "写入引导配置 root=PARTUUID=$ROOT_UUID console=$PLATFORM_BOOT_CONSOLE"
  boot_write_fstab "$WORK/mnt" "$BOOT_UUID" ||
    die "写入启动分区挂载配置失败"

  KERNEL_IMAGE=$(find "$WORK/mnt/boot" -maxdepth 1 -name 'vmlinuz-*' | head -1)
  if [ -z "$KERNEL_IMAGE" ] && [ -f "$WORK/mnt/boot/Image" ]; then
    KERNEL_IMAGE=$WORK/mnt/boot/Image
  fi
  if [ -n "$KERNEL_IMAGE" ] && [ "$KERNEL_IMAGE" != "$WORK/mnt/boot/Image" ]; then
    cp "$KERNEL_IMAGE" "$WORK/mnt/boot/Image"
  fi
  [ -n "$KERNEL_IMAGE" ] || die "未找到内核镜像，启动分区缺少 Image"

  log "装配 ${#PROFILES[@]} 个机型的设备树"
  boot_install "$WORK/mnt" "$WORK/mnt/boot" "$PROFILE_STAGE"
  boot_write_extlinux "$WORK/mnt/boot" "$ROOT_UUID" "$PLATFORM_BOOT_CONSOLE"
  boot_verify "$WORK/mnt/boot" "$PROFILE_STAGE" ||
    die "启动分区装配校验失败"

  if [ -n "${KEYNUX_UBOOT:-}" ]; then
    log "写入引导程序 $KEYNUX_UBOOT（偏移 ${PLATFORM_UBOOT_SEEK_KIB}KiB）"
    dd if="$KEYNUX_UBOOT" of="$LOOP" bs=1024 \
      seek="$PLATFORM_UBOOT_SEEK_KIB" conv=notrunc status=none
  else
    log "未提供 KEYNUX_UBOOT，保留原卡引导区（详见 docs/04-build-and-flash.md）"
  fi

  umount "$WORK/mnt/boot" "$WORK/mnt"
  losetup -d "$LOOP"
  IMAGE_LOOP=
  trap - EXIT
  log "完成: $OUT"
}

trap - EXIT
load_platform
make_profiles
stage_profiles
prepare_rootfs
mount_chroot
install_base
remove_optional_features
create_user
install_kernel_package
build_packages
configure_system
umount -R "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" 2>/dev/null || true
umount "$ROOT/etc/resolv.conf" 2>/dev/null || true
trap - EXIT
make_image
