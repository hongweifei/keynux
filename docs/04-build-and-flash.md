# 构建与烧录

## 构建链

```mermaid
flowchart TB
    A["Arch Linux ARM aarch64 根文件系统<br/>ArchLinuxARM-aarch64-latest.tar.gz"] --> B["arch-chroot 挂载 /dev /proc /sys"]
    B --> C["pacman 安装 base、内核、seatd、wvkbd、PipeWire"]
    C --> D["makepkg 构建 wlroots-0.20"]
    D --> E["makepkg 构建 Keynux 组件包：wm、session、devices、network、services、power、swap、update 与 system/meta"]
    E --> F["系统配置：seatd、keynux.service、账号与组"]
    F --> G["生成 4GiB 镜像：8MiB 偏移 + FAT32 启动分区 + ext4 根分区"]
    G --> H["复制根文件系统与内核、设备树"]
    H --> I["写入 extlinux.conf"]
    I --> J["可选写入 U-Boot"]
    J --> K["keynux-rg35xx-h.img"]
```

## 主机要求

推荐在 Arch Linux 上运行构建脚本；x86_64 主机需要 `qemu-user-static` 与 binfmt 支持：

| 依赖 | 用途 |
| --- | --- |
| `base-devel`、`arch-install-scripts` | `arch-chroot`、`pacman` |
| `qemu-user-static` + binfmt | x86_64 上执行 aarch64 的 pacman 与编译 |
| `dosfstools`、`e2fsprogs`、`util-linux` | 分区、格式化、loop 设备 |
| `curl` | 下载根文件系统 |

## 构建命令

```sh
sudo DEVICE=rg35xx-h \
     KEYNUX_SRC=/path/to/keynux \
     KEYNUX_UBOOT=/path/to/u-boot-sunxi-with-spl.bin \
     SIZE_MB=4096 \
     ./image/build-image.sh
```

| 变量 | 默认 | 说明 |
| --- | --- | --- |
| `DEVICE` | `rg35xx-h` | `rg35xx-h`、`rg35xx-plus`、`rg35xx-sp`、`rg35xx-2024` |
| `PANEL_VARIANT` | 空 | 设为 `rev6` 时使用机型描述中的 `dtb_rev6` |
| `KEYNUX_SRC` | 脚本上级目录 | 源码根目录 |
| `KEYNUX_UBOOT` | 空 | 引导程序镜像，为空时保留目标卡原有引导区 |
| `KEYNUX_KERNEL_PKG` | 空 | 自编译内核包，用于带面板补丁的内核 |
| `KEYNUX_DTB` | 空 | 覆盖机型描述中的设备树文件名 |
| `SIZE_MB` | 4096 | 镜像容量，根分区占其余空间 |
| `ALARM_MIRROR` | 官方镜像站 | 可替换为本地镜像 |

重复执行会复用 `build/image/root`，安装基础包与编译包的步骤具备幂等性。

## 分区与引导配置

| 区域 | 内容 | 说明 |
| --- | --- | --- |
| 0–8MiB | 引导链 | Allwinner BROM 从 8KiB 偏移读取 boot0，U-Boot 紧随其后 |
| p1（8MiB 起，128MiB） | FAT32，卷标 `KEYNUX_BOOT` | `extlinux/`、`Image`、`dtbs/` |
| p2 | ext4，卷标 `KEYNUX_ROOT` | 完整根文件系统 |

`extlinux/extlinux.conf` 由脚本生成，`root=` 使用 `PARTUUID`，保证卡槽顺序变化时仍能找到根分区：

```
LABEL keynux
  LINUX /Image
  FDT /dtbs/sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb
  APPEND root=PARTUUID=<分区 UUID> rw rootwait quiet loglevel=4 console=tty1
```

## 引导链

```mermaid
flowchart LR
    BROM["BootROM"] --> B0["boot0（eGON.BT0）"]
    B0 --> SPL["U-Boot SPL"]
    SPL --> UBOOT["U-Boot proper"]
    UBOOT --> EXT["extlinux.conf"]
    EXT --> K["Image + DTB"]
    K --> INIT["systemd → keynux.service"]
```

- `boot0` 与 U-Boot 需要针对 H700 与具体机型 DDR 参数构建，属于本仓库之外的前置产物。镜像脚本保留 8MiB 前缀并提供 `KEYNUX_UBOOT` 写入点，引导区内容由外部 U-Boot 提供。
- 现有 H700 掌机通常已有可用的引导链。把镜像写入原卡时保留前 8MiB 是最直接的验证路径：`dd` 时使用 `seek` 跳过引导区，或先备份原卡前 8MiB 再写回。
- 需要从零构建时，按目标板补齐 U-Boot 的 DDR 初始化与设备树，产出 `u-boot-sunxi-with-spl.bin` 后用 `KEYNUX_UBOOT` 传入。

## 内核与内屏

主线内核已经包含 H700 的按键、摇杆、WiFi、电源管理节点，但显示链路仍缺三部分：

| 缺失部分 | 影响 | 现状 |
| --- | --- | --- |
| Display Engine 3.3（DE33）节点 | 无 KMS 输出 | 补丁在评审中 |
| LCD Timing Controller（TCON） | 无 DSI 时序 | 同上 |
| 面板节点与供电序列 | 内屏显示依赖该节点 | 需按具体面板补 DTS |

因此当前的显示验证路径是 HDMI：H700 的 HDMI 控制器在主线上可用，通过 micro-HDMI 转接可得到 640x480 或 1280x720 输出。内屏显示需要应用上述补丁并自编译内核，用 `KEYNUX_KERNEL_PKG` 装入镜像。

设备树文件由内核包提供。脚本从机型描述读取文件名，再从 `/boot` 或 `/usr/lib/modules` 查找并复制到启动分区；设备树缺失时打印警告并继续，镜像仍可启动到 HDMI。

## 烧录

```sh
# Linux：直接写整卡
sudo dd if=build/keynux-rg35xx-h.img of=/dev/sdX bs=4M status=progress conv=fsync

# 保留原卡引导区
sudo dd if=build/keynux-rg35xx-h.img of=/dev/sdX bs=4M skip=2 seek=2 conv=notrunc status=progress
```

Windows 下可用 balenaEtcher 或 Rufus 写整卡；保留引导区的做法需要手工处理偏移。

首次启动：

1. `seatd` 与 `keynux.service` 已启用，`getty@tty1` 已禁用，避免文本登录界面与合成器占用 tty。
2. 默认账号 `keynux`，密码 `keynux`，属于 `wheel`、`video`、`input`、`render` 组，`sudo` 免密码。
3. `keynux-swap.service` 启用 zram 与 `/swapfile`。首次启动创建 512MiB 交换文件，根分区需要至少 512MiB 可用空间；空间不足时 zram 仍会启用，交换文件创建失败。
4. 网络由 `iwd` 管理，`systemd-resolved` 负责 DNS；`wireless-regdb` 提供监管数据库，RTL8821CS 的 Wi-Fi 固件由 `linux-firmware` 提供。首次连接：

   ```sh
   keynux-net scan
   keynux-net connect <SSID>
   keynux-net status
   ```

   `keynux-net connect` 在终端提示密码；已保存的网络直接连接。`/etc/iwd/main.conf` 开启 `EnableNetworkConfiguration`，DHCP 地址与路由由 iwd 写入，DNS 通过 resolved 的 stub 解析器提供。

5. 蓝牙由 `bluez` + `bluez-utils` 提供，`bluetooth.service` 随多用户目标启动；RTL8821CS 的蓝牙固件由 `linux-firmware` 提供，`uhid` 模块由 `modules-load.d` 在启动时加载，供 BlueZ 创建 HID 输入设备：

   ```sh
   keynux-bt scan 10
   keynux-bt pair <MAC>
   keynux-bt connect <MAC>
   keynux-bt status
   ```

   已信任设备由 BlueZ 按 `ReconnectAttempts` 自动重连；手柄出现在 `/dev/input/event*` 后由合成器接管，耳机由 PipeWire 自动切换为音频输出。

## 调试

| 场景 | 方法 |
| --- | --- |
| 桌面环境预览界面 | `WAYLAND_DISPLAY=wayland-0 ./build/keynux-wm -W`，在现有 Wayland 会话中开一个窗口 |
| 无显示设备验证窗口逻辑 | `./build/keynux-wm -H -d -c /dev/null`，配合 `keynuxctl` |
| 渲染后端问题 | `WLR_RENDERER=pixman`（软件）或 `gles2`（GPU） |
| 合成器日志 | `-d` 打开 DEBUG，日志同时输出到 stderr |
| 启动失败 | 串口 115200 8N1 接 UART 测试点，或 HDMI 下查看 `journalctl -u keynux` |
| 输入设备确认 | `evtest` 查看 `gpio-keys-gamepad` 与 `adc-joystick` 的键码与轴值 |
| 会话脚本问题 | 单独执行 `keynux-session`，观察 `keynux-launch` 的环境注入 |

常见故障：

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| `无法创建后端` | 无权访问 DRM 或 seatd 未运行 | `systemctl status seatd`，确认用户在 `video`、`input` 组 |
| 应用报缺少 `wl_display` | 在合成器外启动 | 在 `keynux-session` 内启动，或显式设置 `WAYLAND_DISPLAY` |
| 旧程序黑屏或尺寸异常 | 未适配小屏 | `L1 + X` 切换到 `fit`，或在画像中设置缩放 |
| 屏幕键盘不出现 | `wvkbd` 未安装或命令路径错误 | `pacman -S wvkbd`，核对 `osk_command` |
| 中文无法输入 | `fcitx5` 未启动或环境变量被覆盖 | 检查 `ime_command`、`fcitx5 -d --replace` 是否运行；确认 `GTK_IM_MODULE`、`QT_IM_MODULE`、`XMODIFIERS` 指向 `fcitx` |
| 中文显示为问号或方块 | 会话 locale 为 `C`/`POSIX` 或缺少 CJK 字体 | 设置 `LANG=zh_CN.UTF-8`，确认 `LC_ALL`、`LC_CTYPE` 未被设为 `C`/`POSIX`，并已生成 locale、安装 `noto-fonts-cjk` |
| 顶栏不显示 | 界面层未创建或字体加载失败 | 查看 `keynux-wm` 日志中的 `keynux-ui` 记录；顶栏常驻，窗口数变化时保持可见 |
