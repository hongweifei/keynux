#!/bin/bash
# Keynux 镜像构建：产出可直接写入 microSD 的 aarch64 镜像。
#
# 运行环境：Arch Linux aarch64（推荐），或 x86_64 + binfmt/qemu-user-static。
# 依赖：base-devel、arch-install-scripts、qemu-user-static（跨架构时）、dosfstools、
#       e2fsprogs、util-linux、curl。
#
# 机型参数从 data/devices/<DEVICE>.conf 读取，脚本只保留机型白名单与构建流程。
#
# 关键变量：
#   DEVICE=rg35xx-h|rg35xx-plus|rg35xx-sp|rg35xx-2024   目标机型
#   PANEL_VARIANT=rev6   选择机型描述中的 rev6 面板设备树
#   KEYNUX_SRC=仓库根目录
#   KEYNUX_UBOOT=u-boot-sunxi-with-spl.bin 的路径（可选，见 docs/04-build-and-flash.md）
#   KEYNUX_KERNEL_PKG=预编译内核包路径（可选，用于带 DE33/TCON/面板补丁的内核）
#   KEYNUX_DTB=设备树文件名（可选，覆盖机型描述中的设备树）
#   SIZE_MB=4096  镜像容量
set -euo pipefail

KEYNUX_SRC=${KEYNUX_SRC:-$(cd "$(dirname "$0")/.." && pwd)}
. "$KEYNUX_SRC/image/device-profile.sh"
DEVICE=${DEVICE:-rg35xx-h}
WORK=${WORK:-$KEYNUX_SRC/build/image}
OUT=${OUT:-$KEYNUX_SRC/build/keynux-${DEVICE}.img}
SIZE_MB=${SIZE_MB:-4096}
ALARM_MIRROR=${ALARM_MIRROR:-https://mirror.archlinuxarm.org}
ROOT=$WORK/root

log() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m错误:\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "此操作需要 root 权限，用于 chroot 与 loop 设备"
command -v pacstrap >/dev/null || command -v pacman >/dev/null || die "pacman 或 arch-install-scripts 未安装"

case "$DEVICE" in
  rg35xx-h|rg35xx-plus|rg35xx-sp|rg35xx-2024) ;;
  *) die "未识别的机型 $DEVICE" ;;
esac

PROFILE=$KEYNUX_SRC/data/devices/${DEVICE}.conf
[ -f "$PROFILE" ] || die "机型描述文件缺失 $PROFILE"
DEVICE_NAME=$(profile_value "$PROFILE" name)
[ -n "$DEVICE_NAME" ] || die "机型描述缺少 name 字段：$PROFILE"
if [ "${PANEL_VARIANT:-}" = "rev6" ]; then
  PROFILE_DTB=$(profile_dtb "$PROFILE" rev6)
else
  PROFILE_DTB=$(profile_dtb "$PROFILE" base)
fi
DTB=${KEYNUX_DTB:-$PROFILE_DTB}
[ -n "$DTB" ] || die "机型描述缺少设备树字段：$PROFILE"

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
for pkg in wlroots-0.20 keynux-wm keynux-session keynux-devices keynux-network keynux-services keynux-power keynux-swap keynux-update keynux-system keynux-pkg keynux-meta; do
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
  log "写入系统配置（${DEVICE_NAME}）"
  install -Dm644 "$PROFILE" "$ROOT/etc/keynux/devices/${DEVICE}.conf"
  printf '%s\n' "$DEVICE" > "$ROOT/etc/keynux/device"
  install -Dm644 "$KEYNUX_SRC/build/fonts/KeynuxSans.otf" \
    "$ROOT/usr/share/fonts/keynux/KeynuxSans.otf"
  install -Dm644 "$KEYNUX_SRC/data/session/99-keynux-fonts.conf" \
    "$ROOT/etc/fonts/conf.d/99-keynux-fonts.conf"
  arch-chroot "$ROOT" bash -c "
    ln -sf /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
    sed -i 's/^#zh_CN.UTF-8 UTF-8/zh_CN.UTF-8 UTF-8/' /etc/locale.gen
    sed -i 's/^#en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen
    locale-gen
    printf 'LANG=zh_CN.UTF-8\\n' > /etc/locale.conf
    hwclock --systohc || true
    echo keynux > /etc/hostname
    printf '127.0.0.1 localhost\n::1 localhost\n127.0.1.1 keynux\n' > /etc/hosts
    systemctl enable seatd iwd systemd-timesyncd systemd-resolved bluetooth keynux-pkgd keynux-swap
    systemctl add-wants multi-user.target bluetooth.service
    ln -sf /run/systemd/resolve/stub-resolv.conf /etc/resolv.conf
    systemctl disable getty@tty1.service || true
    systemctl enable keynux.service
    fc-cache -f
    mkinitcpio -P
  "
}

make_image() {
  log "创建 ${SIZE_MB}MiB 磁盘镜像"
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
  mkdir -p "$WORK/mnt/boot/extlinux"
  cat > "$WORK/mnt/boot/extlinux/extlinux.conf" <<BOOT
DEFAULT keynux
PROMPT 0
TIMEOUT 0

LABEL keynux
  LINUX /Image
  FDT /dtbs/${DTB}
  APPEND root=PARTUUID=${ROOT_UUID} rw rootwait quiet loglevel=4 console=tty1
BOOT

  mkdir -p "$WORK/mnt/boot/dtbs"
  KERNEL_IMAGE=$(find "$WORK/mnt/boot" -maxdepth 1 -name 'vmlinuz-*' | head -1)
  if [ -z "$KERNEL_IMAGE" ] && [ -f "$WORK/mnt/boot/Image" ]; then
    KERNEL_IMAGE=$WORK/mnt/boot/Image
  fi
  if [ -n "$KERNEL_IMAGE" ] && [ "$KERNEL_IMAGE" != "$WORK/mnt/boot/Image" ]; then
    cp "$KERNEL_IMAGE" "$WORK/mnt/boot/Image"
  fi
  [ -n "$KERNEL_IMAGE" ] || log "警告: 未找到内核镜像，启动分区缺少 Image"

  DTB_PATH=$(find "$WORK/mnt/boot" "$WORK/mnt/usr/lib/modules" \
    -name "${DTB}" 2>/dev/null | head -1)
  if [ -n "$DTB_PATH" ]; then
    cp "$DTB_PATH" "$WORK/mnt/boot/dtbs/${DTB}"
  else
    log "警告: 未找到 ${DTB}，请确认内核包含 H700 设备树"
  fi

  if [ -n "${KEYNUX_UBOOT:-}" ]; then
    log "写入引导程序 $KEYNUX_UBOOT"
    dd if="$KEYNUX_UBOOT" of="$LOOP" bs=1024 seek=8 conv=notrunc status=none
  else
    log "未提供 KEYNUX_UBOOT，保留原卡引导区（详见 docs/04-build-and-flash.md）"
  fi

  umount "$WORK/mnt/boot" "$WORK/mnt"
  losetup -d "$LOOP"
  log "完成: $OUT"
}

trap - EXIT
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
