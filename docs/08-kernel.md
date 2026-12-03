# 内核包

`linux-keynux` 将 H700 的显示链路整理为一个可安装的 Arch 包，提供主线内核缺少的 DE33、TCON 与面板节点支持；Keynux 合成器保持原状。

## 组成

| 输入 | 版本或来源 | 作用 |
| --- | --- | --- |
| Linux 源码 | 7.2，`linux-7.2.tar.xz` | 主线内核 |
| `0002-rg35xx-enable-HDMI-LCD.patch` | ROCKNIX H700 补丁 | DE33 bus、clock、planes、mixer，TCON，H616 显示节点，RG35XX LCD、HDMI 与 GPIO 背光 |
| `0003-Update-sun8i_tcon_top.c.patch` | 同上 | TCON top 时钟与端口修正 |
| `0110-v2_20250226_..._generic_mipi_panel_driver.patch` | 同上 | `panel-mipi` 通用面板驱动，从固件文件读取时序与初始化序列；`get_modes` 只上报模式，不重复创建方向属性 |
| `0111-rg35xx-2024-use-panel-mipi-dpi-spi-driver.patch` | 同上 | 把 RG35XX 的面板节点切到 `panel-mipi-dpi-spi` |
| `0155-sun4i-set-rgb-connector-as-DSI.patch` | 同上 | 把 sun4i RGB 连接器声明为 DSI，匹配面板链路 |
| `config.aarch64` | ROCKNIX H700 配置，清空 initramfs 占位符 | 含 `SUN50I_DE2_BUS`、`DRM_SUN4I`、`DRM_PANFROST`、`DRM_PANEL_MIPI`、`PWM_SUN4I`、`BACKLIGHT_PWM` |
| `dts/*-rev6-panel.dts`、`*-sp-v2-panel.dts` | ROCKNIX DTS，属性改为 `keynux-dt-id` | 新 PCB 与 SP v2 面板变体 |
| `keynux-panel-firmware` | `.panel` 二进制 | `panel-mipi` 在运行时读取的面板数据 |

## 补丁与配置要点

- `0002` 的一处 hunk 基于较旧源码，应用时需要 `-F3`；`0110` 需要 `-F2`。两个 fuzz 都已通过 `make dtbs` 验证，合并后的 DTB 含 `display-engine`、`de33`、`tcon_lcd0`、`spi-gpio` 与 `panel@0`。
- 配置来自 ROCKNIX 的 `linux.aarch64.conf`，只把 `CONFIG_INITRAMFS_SOURCE` 从构建系统占位符 `@INITRAMFS_SOURCE@` 改为空字符串。Keynux 以 `root=PARTUUID` 挂载 ext4，initramfs 保持为空；`MMC_SUNXI`、`EXT4_FS`、`DEVTMPFS_MOUNT` 均为内建。
- 内核版本字符串为 `7.2.0`，模块安装到 `/usr/lib/modules/7.2.0/`。
- `panel-mipi` 读取 `/usr/lib/firmware/panels/<compatible>.panel`，文件名取设备树 `compatible` 的第一项。Plus 用 `anbernic,rg35xx-plus-panel.panel`，rev6 用 `anbernic,rg35xx-plus-rev6-panel.panel`，SP v2 用 `anbernic,rg35xx-sp-v2-panel.panel`。

## 构建

包目录为 `packages/linux-keynux/`，标准 `makepkg` 流程：

```sh
cd packages/linux-keynux
CROSS_COMPILE=aarch64-linux-gnu- makepkg -A
```

在 aarch64 Arch 上原生编译时去掉 `CROSS_COMPILE`。源码默认从清华镜像下载，校验和与 ROCKNIX 的 `PKG_SHA256` 一致。构建产物体积主要来自 `Image` 与模块，2 核 4GiB 主机可完成，耗时取决于磁盘与 CPU 配额。

面板数据单独打包：

```sh
cd packages/keynux-panel-firmware
makepkg -A
```

两个包都产出后，把 `KEYNUX_KERNEL_PKG` 指向 `linux-keynux-7.2-1-aarch64.pkg.tar.zst`，镜像脚本会跳过官方 `linux-aarch64`，安装自编内核。

## 包内容

| 路径 | 内容 |
| --- | --- |
| `/boot/Image` | 未压缩 arm64 内核 |
| `/boot/config-keynux` | 构建配置 |
| `/boot/System.map-keynux` | 符号表 |
| `/boot/dtbs/allwinner/sun50i-h700-anbernic-rg35xx-*.dtb` | 四款基础 DTB 与 rev6、SP v2 变体 |
| `/usr/lib/modules/7.2.0/` | 模块与 `modules.dep` |

`/boot` 在运行时是启动分区 p1 的挂载点，`Image` 与 DTB 直接写入 p1。内核包安装的 DTB 以 `dtbs/allwinner/` 为规范来源，`keynux-boot commit` 再生成 `dtbs/` 下的扁平文件与 U-Boot 别名，避免启动时读到上一代设备树。

`keynux-panel-firmware` 安装到 `/usr/lib/firmware/panels/`。Arch 的 `/lib` 指向 `/usr/lib`，内核固件加载器可以找到。

## 验证顺序

1. **设备树编译**：`make dtbs` 成功，反编译 `-rev6-panel.dtb` 后能看到 `panel@0` 的 compatible 为 `anbernic,rg35xx-plus-rev6-panel`、`panel-mipi-dpi-spi`，并且 `display-engine`、`tcon_lcd0` 存在。
2. **符号与模块**：`modinfo panel-mipi` 能读到模块信息，`modules.dep` 含 `panel-mipi.ko`；`Image` 的 arm64 头前 4 字节为 `ARM\x64`。
3. **镜像装配**：`build-image.sh` 日志包含内核镜像与 DTB 的装配记录，启动分区含 `Image`、当前平台机型的 `dtbs/<DTB>`、`dtbs/<平台厂商目录>/<DTB>` 与 `extlinux/extlinux.conf`，并写入 `FDTDIR /dtbs`。
4. **真机**：先烧录参考发行版确认面板与 PCB 版本，再烧录 Keynux；出现花屏或闪烁时改用另一套 DTB。启动后用 `tests/device-probe.sh` 采集 `drm`、`tcon_lcd`、`panel`、背光与输入设备状态。

## 边界

- DE33 补丁仍在 dri-devel 评审，未进入主线；内核升级到 7.3 或更高版本时需要重新对照补丁上下文。
- rev6 与 SP v2 的显示依赖 `.panel` 数据。数据来源与再分发条件见 `packages/keynux-panel-firmware/LICENSE`；对外分发前需确认许可。
- 当前包的 initramfs 保持为空。根分区使用 ext4，存储驱动内建；改用 LUKS、LVM 或外置 USB 根文件系统时需要补充 initramfs。
- U-Boot 由外部提供。引导链按 `docs/04-build-and-flash.md` 的 `KEYNUX_UBOOT` 路径处理。
- 早期 H700 批次已在实机验证内屏直接点亮。设备树编译与包装配属于构建期验证；rev6、SP v2 等面板变体的时序、背光极性与按键映射仍需逐批确认。
