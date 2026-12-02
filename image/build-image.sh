#!/bin/bash
# Keynux 镜像构建：产出可写入多款设备的统一 aarch64 镜像。
#
# 运行环境：Arch Linux aarch64（推荐），或 x86_64 + binfmt/qemu-user-static。
# 依赖：base-devel、arch-install-scripts、qemu-user-static（跨架构时）、dosfstools、
#       e2fsprogs、util-linux、curl。
#
# 机型描述放在 data/devices/*.conf。镜像默认包含全部机型，启动时由 U-Boot
# 通过 FDTDIR 选择当前板型的 DTB，运行时的 Keynux 再按设备树标识加载对应 profile。
#
# 关键变量：
#   DEVICES=rg35xx-h,rg35xx-plus   只构建指定机型；为空时构建全部
#   KEYNUX_SRC=仓库根目录
#   KEYNUX_UBOOT=u-boot-sunxi-with-spl.bin 的路径（可选，见 docs/04-build-and-flash.md）
#   KEYNUX_KERNEL_PKG=预编译内核包路径（可选，用于带 DE33/TCON/面板补丁的内核）
#   SIZE_MB=4096  镜像容量
set -euo pipefail

KEYNUX_SRC=${KEYNUX_SRC:-$(cd "$(dirname "$0")/.." && pwd)}
. "$KEYNUX_SRC/image/device-profile.sh"
. "$KEYNUX_SRC/image/boot-files.sh"
WORK=${WORK:-$KEYNUX_SRC/build/image}
OUT=${OUT:-$KEYNUX_SRC/build/keynux-multi.img}
SIZE_MB=${SIZE_MB:-4096}
ALARM_MIRROR=${ALARM_MIRROR:-https://mirror.archlinuxarm.org}
ROOT=$WORK/root
PROFILE_DIR=$KEYNUX_SRC/data/devices

log() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m错误:\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "此操作需要 root 权限，用于 chroot 与 loop 设备"
command -v pacstrap >/dev/null || command -v pacman >/dev/null || die "pacman 或 arch-install-scripts 未安装"

make_profiles() {
  PROFILES=()
  if [ -n "${DEVICES:-}" ]; then
    local id profile
    for id in ${DEVICES//,/ }; do
      profile=$PROFILE_DIR/$id.conf
      [ -f "$profile" ] || die "机型描述文件缺失 $profile"
      PROFILES+=("$profile")
    done
  else
    mapfile -t PROFILES < <(profile_paths "$PROFILE_DIR")
  fi
  [ "${#PROFILES[@]}" -gt 0 ] || die "没有可用的机型描述：$PROFILE_DIR"

  local profile id
  local -A seen=()
  for profile in "${PROFILES[@]}"; do
    id=$(profile_value "$profile" id) || die "机型描述无法读取：$profile"
    [ -n "$id" ] || die "机型描述缺少 id：$profile"
    [ -z "${seen[$id]:-}" ] || die "机型 id 重复：$id"
    seen[$id]=1
    [ -n "$(profile_dtb "$profile" base)" ] ||
      die "机型描述缺少 dtb：$profile"
    [ -n "$(profile_value "$profile" soc)" ] ||
      die "机型描述缺少 soc：$profile"
    [ -n "$(profile_vendor "$profile")" ] ||
      die "机型描述缺少 vendor：$profile"
    [ -n "$(profile_aliases "$profile")" ] ||
      die "机型描述缺少 aliases：$profile"
  done
}

prepare_rootfs() {
  mkdir -p "$WORK"
  if [ ! -x "$ROOT/usr/bin/pacman" ]; then
    log "下载 Arch Linux ARM aarch64 根文件系统"
    curl -L --fail -o "$WORK/alarm.tar.gz" \
      "$ALARM_MIRROR/aarch64/ArchLinuxARM-aarch64-latest.tar.gz"
    mkdir -p "$ROOT"
    tar -xzf "$WORK/alarm.tar.gz" -C "$ROOT"
  fi
}

mount_chroot() {
  mount --bind /dev "$ROOT/dev"
  mount -t proc proc "$ROOT/proc"
  mount -t sysfs sys "$ROOT/sys"
  mount --bind /etc/resolv.conf "$ROOT/etc/resolv.conf"
  trap 'umount -R "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" 2>/dev/null || true; umount "$ROOT/etc/resolv.conf" 2>/dev/null || true' EXIT
}

install_base() {
  log "安装基础系统与运行依赖"
  # 指定预编译内核时跳过 Arch 官方内核，避免覆盖 /boot 下的自编内核
  local kernel_pkgs=(linux-aarch64 linux-firmware mkinitcpio)
  [ -n "${KEYNUX_KERNEL_PKG:-}" ] && kernel_pkgs=(linux-firmware mkinitcpio)
  arch-chroot "$ROOT" pacman -Syu --noconfirm --needed \
    base base-devel "${kernel_pkgs[@]}" \
    meson ninja git curl seatd xorg-xwayland foot wvkbd \
    fcitx5 fcitx5-chinese-addons fcitx5-gtk fcitx5-qt \
    pipewire pipewire-pulse wireplumber iwd bluez bluez-utils wireless-regdb \
    noto-fonts ttf-dejavu xcursor-themes sudo nano polkit openssh \
    dosfstools e2fsprogs util-linux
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
  mkdir -p "$ROOT/root/keynux"
  cp -a "$KEYNUX_SRC"/{src,include,third_party,data,packages,meson.build} "$ROOT/root/keynux/"
  cat > "$ROOT/root/build.sh" <<'INNER'
set -euo pipefail
export KEYNUX_SRC=/root/keynux
chown -R keynux:keynux /root/keynux
cd /root/keynux/packages
for pkg in wlroots-0.20 keynux-wm keynux-session keynux-devices keynux-boot keynux-network keynux-services keynux-power keynux-swap keynux-update keynux-system keynux-pkg keynux-meta; do
  su keynux -c "cd $pkg && KEYNUX_SRC=/root/keynux makepkg -si --noconfirm"
done
INNER
  arch-chroot "$ROOT" bash /root/build.sh
}

install_kernel_package() {
  if [ -n "${KEYNUX_KERNEL_PKG:-}" ]; then
    log "安装预编译内核 $KEYNUX_KERNEL_PKG"
    install -Dm644 "$KEYNUX_KERNEL_PKG" "$ROOT/root/kernel.pkg.tar.zst"
    arch-chroot "$ROOT" pacman -U --noconfirm /root/kernel.pkg.tar.zst
  fi
}

configure_system() {
  log "写入多机型系统配置（${#PROFILES[@]} 个机型）"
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
  install -Dm644 "$KEYNUX_SRC/build/fonts/KeynuxSans.otf" \
    "$ROOT/usr/share/fonts/keynux/KeynuxSans.otf"
  install -Dm644 "$KEYNUX_SRC/data/session/99-keynux-fonts.conf" \
    "$ROOT/etc/fonts/conf.d/99-keynux-fonts.conf"
  boot_write_fstab "$ROOT" || die "写入启动分区挂载配置失败"
  arch-chroot "$ROOT" bash -c "
    ln -sf /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
    sed -i 's/^#zh_CN.UTF-8 UTF-8/zh_CN.UTF-8 UTF-8/' /etc/locale.gen
    sed -i 's/^#en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen
    locale-gen
    printf 'LANG=zh_CN.UTF-8\\n' > /etc/locale.conf
    hwclock --systohc || true
    echo keynux > /etc/hostname
    printf '127.0.0.1 localhost\n::1 localhost\n127.0.1.1 keynux\n' > /etc/hosts
    systemctl enable seatd iwd systemd-timesyncd systemd-resolved bluetooth keynux-pkgd keynux-swap keynux-boot-recover
    systemctl add-wants multi-user.target bluetooth.service
    ln -sf /run/systemd/resolve/stub-resolv.conf /etc/resolv.conf
    systemctl disable getty@tty1.service || true
    systemctl enable keynux.service
    fc-cache -f
    mkinitcpio -P
  "
}

image_cleanup() {
  set +e
  mountpoint -q "$WORK/mnt/boot" && umount "$WORK/mnt/boot"
  mountpoint -q "$WORK/mnt" && umount "$WORK/mnt"
  [ -n "${IMAGE_LOOP:-}" ] && losetup -d "$IMAGE_LOOP"
}

make_image() {
  log "创建 ${SIZE_MB}MiB 磁盘镜像"
  trap image_cleanup EXIT
  mkdir -p "$(dirname "$OUT")"
  rm -f "$OUT"
  truncate -s "${SIZE_MB}M" "$OUT"
  # 前 8MiB 留给 Allwinner 引导链（boot0 / U-Boot），首个分区从 8MiB 开始
  sfdisk "$OUT" <<'PART'
label: dos
start=8MiB, size=128MiB, type=c, bootable
type=83
PART
  LOOP=$(losetup -Pf --show "$OUT")
  IMAGE_LOOP=$LOOP
  mkfs.vfat -F 32 -n KEYNUX_BOOT "${LOOP}p1" >/dev/null
  mkfs.ext4 -q -L KEYNUX_ROOT "${LOOP}p2"
  mkdir -p "$WORK/mnt"
  mount "${LOOP}p2" "$WORK/mnt"
  mkdir -p "$WORK/mnt/boot"
  mount "${LOOP}p1" "$WORK/mnt/boot"

  log "复制根文件系统"
  cp -a "$ROOT/." "$WORK/mnt/"

  ROOT_UUID=$(blkid -s PARTUUID -o value "${LOOP}p2")
  log "写入引导配置 root=PARTUUID=$ROOT_UUID"

  KERNEL_IMAGE=$(find "$WORK/mnt/boot" -maxdepth 1 -name 'vmlinuz-*' | head -1)
  if [ -z "$KERNEL_IMAGE" ] && [ -f "$WORK/mnt/boot/Image" ]; then
    KERNEL_IMAGE=$WORK/mnt/boot/Image
  fi
  if [ -n "$KERNEL_IMAGE" ] && [ "$KERNEL_IMAGE" != "$WORK/mnt/boot/Image" ]; then
    cp "$KERNEL_IMAGE" "$WORK/mnt/boot/Image"
  fi
  [ -n "$KERNEL_IMAGE" ] || die "未找到内核镜像，启动分区缺少 Image"

  log "装配 ${#PROFILES[@]} 个机型的设备树"
  boot_install "$WORK/mnt" "$WORK/mnt/boot" "$PROFILE_DIR"
  boot_write_extlinux "$WORK/mnt/boot" "$ROOT_UUID"
  boot_verify "$WORK/mnt/boot" "$PROFILE_DIR" ||
    die "启动分区装配校验失败"

  if [ -n "${KEYNUX_UBOOT:-}" ]; then
    log "写入引导程序 $KEYNUX_UBOOT；多机型镜像应保留目标卡引导区"
    dd if="$KEYNUX_UBOOT" of="$LOOP" bs=1024 seek=8 conv=notrunc status=none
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
make_profiles
prepare_rootfs
mount_chroot
install_base
create_user
install_kernel_package
build_packages
configure_system
umount -R "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" 2>/dev/null || true
umount "$ROOT/etc/resolv.conf" 2>/dev/null || true
trap - EXIT
make_image
