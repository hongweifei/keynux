# 构建与烧录

## 构建链

```mermaid
flowchart TB
    P["data/platforms/*.conf<br/>架构、根文件系统、内核包、分区几何"] --> A["平台根文件系统归档"]
    A --> B["arch-chroot 挂载 /dev /proc /sys"]
    B --> C["pacman 安装 base、平台内核包、seatd、PipeWire；wvkbd 可用时安装"]
    C --> W["makepkg 构建 wlroots-0.20"]
    W --> E["makepkg 构建 Keynux 组件包：wm、session、devices、boot、network、services、power、swap、update 与 system/meta"]
    D["data/devices/*.conf<br/>platform、DTB、面板、输入"] --> E
    E --> F["系统配置：seatd、keynux.service、账号与组、/etc/keynux/platform"]
    F --> G["按平台几何生成镜像：引导偏移 + FAT32 启动分区 + ext4 根分区"]
    G --> H["复制根文件系统、内核与当前平台机型设备树"]
    H --> I["写入 FDTDIR /dtbs"]
    I --> J["可选写入 U-Boot"]
    J --> K["build/keynux-<platform>.img"]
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
sudo KEYNUX_SRC=/path/to/keynux \
     PLATFORM=allwinner-h700 \
     KEYNUX_UBOOT=/path/to/u-boot-sunxi-with-spl.bin \
     SIZE_MB=8192 \
     ./image/build-image.sh
```

平台描述提供根文件系统、内核包、分区几何与卷标。只有一个平台时可以省略 `PLATFORM`；存在多个平台时必须指定。默认构建该平台的全部机型。调试单个机型时设置 `DEVICES=rg35xx-h`；多个机型用逗号分隔。

| 变量 | 默认 | 说明 |
| --- | --- | --- |
| `PLATFORM` | 单平台时自动选择 | 平台 id，对应 `data/platforms/<id>.conf` |
| `DEVICES` | 空 | 只构建指定机型，逗号分隔；为空时构建当前平台全部机型 |
| `KEYNUX_SRC` | 脚本上级目录 | 源码根目录 |
| `KEYNUX_UBOOT` | 空 | 引导程序镜像，为空时保留目标卡原有引导区 |
| `KEYNUX_KERNEL_PKG` | 空 | 自编译内核包，用于带面板补丁的内核；为空时安装平台 `kernel_fallback_package` |
| `KEYNUX_WVKBD_PKG` | 空 | 预编译 `wvkbd` 包；仓库缺少屏幕键盘包时用它装入镜像 |
| `KEYNUX_ROOTFS_URL` | 平台 `rootfs_url` | 覆盖平台根文件系统地址，用于本地镜像 |
| `OUT` | `build/keynux-<platform>.img` | 输出镜像路径 |
| `SIZE_MB` | 8192 | 镜像容量，根分区占其余空间；基础根文件系统安装后约 4.7 GB，低于 8 GB 会写入失败 |

重复执行会复用 `build/image/root`，安装基础包与编译包的步骤具备幂等性。

`wvkbd` 不在当前 ArchLinuxARM 仓库。需要屏幕键盘时，在 `packages/wvkbd` 用 `CARCH=aarch64 makepkg` 生成 `wvkbd-0.21-1-aarch64.pkg.tar.zst`，把包路径传给 `KEYNUX_WVKBD_PKG`。脚本会用 `pacman -U` 装入镜像，`osk_command` 保持不变。

## 分区与引导配置

以下数值来自 `data/platforms/allwinner-h700.conf`；其他平台由各自配置决定。

| 区域 | 内容 | 说明 |
| --- | --- | --- |
| 0–8MiB | 引导链 | Allwinner BROM 从 8KiB 偏移读取 boot0，U-Boot 紧随其后 |
| p1（8MiB 起，128MiB） | FAT32，卷标 `KEYNUX_BOOT` | `extlinux/`、`Image`、当前平台机型的 `dtbs/` 与厂商子目录 |
| p2 | ext4，卷标 `KEYNUX_ROOT` | 完整根文件系统 |

p1 在镜像中写入 `Image`、`dtbs/` 与 `extlinux/`，在运行时通过 `/etc/fstab` 的 `PARTUUID=<p1>` 挂载到 `/boot`。分区创建后由构建脚本读取 p1 的 PARTUUID 写入根文件系统，避免卷标尚未被 udev 建立时启动挂载超时。这份挂载关系是系统更新的一部分：`keynux-update` 安装前由 `keynux-boot begin` 备份 `/boot`，安装后由 `keynux-boot commit` 规范化 DTB 布局并校验，失败时恢复旧启动文件。

`extlinux/extlinux.conf` 由脚本生成，`root=` 使用 `PARTUUID`，保证卡槽顺序变化时仍能找到根分区。`FDTDIR` 让 U-Boot 按当前板型选择设备树：

```
LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=<分区 UUID> rw rootwait loglevel=7 console=<平台 console>
```

启动分区同时提供 `dtbs/<DTB>` 与 `dtbs/<平台厂商目录>/<DTB>`。每个机型描述的 `aliases` 列出 U-Boot 回退文件名，构建时在扁平与厂商目录各复制一份；当前 H700 机型的别名形如 `sun50i-h700-<机型>.dtb` 与 `sun50i-h700-anbernic-<机型>.dtb`。装配逻辑从平台描述读取厂商目录，不包含平台名称。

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

- `boot0` 与 U-Boot 由 `packages/u-boot-keynux/build.sh` 生成，包含 LPDDR3 与 LPDDR4 两种 DRAM 配置。镜像脚本按平台 `boot_offset_mib` 保留引导前缀，并按 `uboot_seek_kib` 提供 `KEYNUX_UBOOT` 写入点；写入单一 U-Boot 只适合单板调试，不能保证跨机型引导。
- 现有 H700 掌机通常已有可用的引导链。把镜像写入原卡时保留前 8MiB 是最直接的跨机型验证路径：`dd` 时使用 `seek` 跳过引导区，或先备份原卡前 8MiB 再写回。
- 需要从零构建时，用 `packages/u-boot-keynux/build.sh` 选择目标 DRAM 变体，产出 `u-boot-sunxi-with-spl.bin` 后用 `KEYNUX_UBOOT` 传入。要让同一个引导链覆盖全部机型，U-Boot 需要能按板型选择正确的 DDR 配置。

## 内核与内屏

主线内核已经包含 H700 的按键、摇杆、WiFi、电源管理节点，但显示链路仍缺三部分：

| 缺失部分 | 影响 | 现状 |
| --- | --- | --- |
| Display Engine 3.3（DE33）节点 | 无 KMS 输出 | 本地补丁已随 `linux-keynux` 提供，上游评审中 |
| LCD Timing Controller（TCON） | 无 DSI 时序 | 同上 |
| 面板节点与供电序列 | 内屏显示依赖该节点 | 早期批次已实机点亮；其他面板变体按具体 DTB 补 DTS |

因此 HDMI 仍是通用验证路径：H700 的 HDMI 控制器在主线上可用，通过 micro-HDMI 转接可得到 640x480 或 1280x720 输出。内屏需要应用上述补丁并自编译内核，用 `KEYNUX_KERNEL_PKG` 装入镜像；早期批次已经验证内屏直接点亮，rev6、SP v2 等面板变体仍需逐批确认。

设备树文件由内核包提供。构建脚本遍历当前平台的机型描述，从 `/boot` 或 `/usr/lib/modules` 查找 `dtb` 与 `dtb_rev6`，去重后复制到启动分区；任一机型的设备树缺失时终止构建，避免产出无法覆盖该平台机型的镜像。内核包在运行时的安装目标是 `dtbs/<平台厂商目录>/`，`keynux-boot commit` 再从这里重建扁平 `dtbs/<dtb>` 与 `aliases`。根文件系统内的 `keynux-devices` 安装全部 `/usr/share/keynux/platforms/*.conf` 与 `/usr/share/keynux/devices/*.conf`，镜像在 `/etc/keynux/platform` 记录所用平台，启动事务只校验该平台的机型。

## 烧录

```sh
# Linux：写整卡（构建时已通过 KEYNUX_UBOOT 写入引导链）
sudo dd if=build/keynux-allwinner-h700.img of=/dev/sdX bs=4M status=progress conv=fsync

# 未提供 KEYNUX_UBOOT：先备份原卡 U-Boot 区（8 KiB–8 MiB），再写整卡并恢复
sudo dd if=/dev/sdX of=uboot-backup.bin bs=512 skip=16 count=16368 status=progress
sudo dd if=build/keynux-allwinner-h700.img of=/dev/sdX bs=4M status=progress conv=fsync
sudo dd if=uboot-backup.bin of=/dev/sdX bs=512 seek=16 conv=notrunc status=progress
```

整卡写入会覆盖原引导链；备份范围从 8 KiB 开始，保留镜像写入的分区表。目标卡容量至少 8 GiB，建议使用 16 GB 或更大的卡。Windows 下可用 balenaEtcher 或 Rufus 写整卡，但恢复原卡 U-Boot 需要额外的扇区级工具，优先在 Linux 下完成。

首次启动：

1. U-Boot 读取 `extlinux.conf`，按 `FDTDIR /dtbs` 与当前板型选择设备树；Keynux 启动后按 `keynux-dt-id` 或 `compatible` 匹配机型描述。无需为每张卡修改配置。
2. `seatd` 与 `keynux.service` 已启用，平台 console 对应的 `getty@` 已禁用，避免文本登录界面与合成器占用同一 tty。
3. 默认账号 `keynux`，密码 `keynux`，属于 `wheel`、`video`、`input`、`render` 组，`sudo` 免密码。
4. `keynux-swap.service` 启用 zram 与 `/swapfile`。首次启动创建 512MiB 交换文件，根分区需要至少 512MiB 可用空间；空间不足时 zram 仍会启用，交换文件创建失败。
5. 网络由 `iwd` 管理，`systemd-resolved` 负责 DNS；`wireless-regdb` 提供监管数据库，RTL8821CS 的 Wi-Fi 固件由 `linux-firmware` 提供。首次连接：

   ```sh
   keynux-net scan
   keynux-net connect <SSID>
   keynux-net status
   ```

   `keynux-net connect` 在终端提示密码；已保存的网络直接连接。`/etc/iwd/main.conf` 开启 `EnableNetworkConfiguration`，DHCP 地址与路由由 iwd 写入，DNS 通过 resolved 的 stub 解析器提供。

6. 蓝牙不进入基础镜像，由应用管理的“蓝牙”按需安装 `bluez-keynux`；该包带入 `bluez`、`bluez-utils`、控制器配置、`uhid` 模块与 `bluetooth.service` 启用链接。RTL8821CS 的蓝牙固件由 `linux-firmware` 提供。安装后可用 `keynux bluetooth` 或 `keynux-bt` 管理：

   ```sh
   keynux apps install bluez-keynux
   keynux-bt scan 10
   keynux-bt pair <MAC>
   keynux-bt connect <MAC>
   keynux-bt status
   ```

   已信任设备由 BlueZ 按 `ReconnectAttempts` 自动重连；手柄出现在 `/dev/input/event*` 后由合成器接管，耳机由 PipeWire 自动切换为音频输出。设置中心的“网络与蓝牙”页在未安装时显示“未安装”，安装后可直接启停服务与设置开机自启。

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
| 屏幕键盘不出现 | `wvkbd` 未安装或命令路径错误 | 当前 ArchLinuxARM 仓库没有 `wvkbd`；用 `packages/wvkbd` 构建本地包，并通过 `KEYNUX_WVKBD_PKG` 装入镜像 |
| 中文无法输入 | `fcitx5` 未启动或环境变量被覆盖 | 检查 `ime_command`、`fcitx5 -d --replace` 是否运行；确认 `GTK_IM_MODULE`、`QT_IM_MODULE`、`XMODIFIERS` 指向 `fcitx` |
| 中文显示为问号或方块 | 会话 locale 为 `C`/`POSIX` 或缺少 CJK 字体 | 设置 `LANG=zh_CN.UTF-8`，确认 `LC_ALL`、`LC_CTYPE` 未被设为 `C`/`POSIX`，并已生成 locale、安装 `noto-fonts-cjk` |
| 顶栏不显示 | 界面层未创建或字体加载失败 | 查看 `keynux-wm` 日志中的 `keynux-ui` 记录；顶栏常驻，窗口数变化时保持可见 |
