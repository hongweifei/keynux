# 平台与机型

Keynux 用两层描述组织硬件差异：平台描述负责构建与启动链的共性参数，机型描述只负责板级差异。首发平台是 Allwinner H700，覆盖 RG35XX H、RG35XX Plus、RG35XX SP 与 RG35XX 2024。

```mermaid
flowchart TB
    P["data/platforms/*.conf<br/>arch / soc / 根文件系统 / 内核包<br/>分区几何 / 卷标 / console / 引导偏移"]
    D["data/devices/*.conf<br/>platform / dtb / aliases / panel<br/>分辨率 / 摇杆 / 指针"]
    P --> D
    P --> PKG["keynux-devices<br/>/usr/share/keynux/platforms/"]
    D --> PKG2["keynux-devices<br/>/usr/share/keynux/devices/"]
    P --> BUILD["build-image.sh<br/>选择根文件系统、内核、分区布局"]
    D --> DTB["启动分区 dtbs/<br/>含厂商子目录"]
    DTB --> KERNEL["Image + 当前机型 DTB"]
    KERNEL --> DETECT["读取 keynux-dt-id / model / compatible"]
    PKG2 --> DETECT
    DETECT --> CFG["机型默认值<br/>摇杆、指针、面板参数"]
```

平台配置位于 `data/platforms/<platform>.conf`，机型通过 `platform` 字段引用平台。设备描述不再写 `soc` 或 `vendor`；构建脚本、启动事务和测试都从平台描述解析这些值。

## 镜像布局

| 位置 | 内容 |
| --- | --- |
| 引导偏移之前 | 目标卡原有的引导链；H700 平台为 Allwinner boot0 与 U-Boot |
| p1 启动分区 | `Image`、`extlinux/extlinux.conf`、当前平台机型的 `dtbs/` 与厂商子目录 |
| p2 根分区 | 完整根文件系统、`/usr/share/keynux/platforms/*.conf` 与 `/usr/share/keynux/devices/*.conf` |

启动偏移、启动分区尺寸、卷标、console 与 U-Boot 写入偏移都由平台描述决定。H700 当前使用 8MiB 偏移、128MiB 启动分区、`KEYNUX_BOOT`、`KEYNUX_ROOT`、`tty1` 与 8KiB 引导偏移。

镜像在 `/etc/keynux/platform` 写入已安装的平台 id。启动事务据此只校验当前平台的机型，不会要求同一套包内其他平台的设备树。

`extlinux.conf` 使用 `FDTDIR /dtbs`，不固定单个 `FDT`：

```
LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=<分区 UUID> rw rootwait loglevel=7 console=<平台 console>
```

镜像不写 `/etc/keynux/device`。该文件仍可用于调试时强制指定机型，正式启动以设备树标识为准。

## 平台字段

平台描述位于 `data/platforms/`，安装后进入 `/usr/share/keynux/platforms/`。

| 字段 | 说明 |
| --- | --- |
| `id` | 平台标识，与文件名一致，只允许字母、数字、点、下划线与连字符 |
| `name` | 展示名称 |
| `arch` | 目标架构 |
| `soc` | SoC 标识 |
| `dtb_vendor` | 设备树厂商子目录 |
| `rootfs_url` | 根文件系统归档地址 |
| `kernel_packages` | 安装阶段的内核依赖包，空格分隔 |
| `kernel_package` | 平台内核包名 |
| `kernel_fallback_package` | 未提供 `KEYNUX_KERNEL_PKG` 时安装的回退内核 |
| `kernel_source_dir` | 内核源码目录，用于校验 DTS |
| `panel_package` | 面板固件包名 |
| `panel_source_dir` | 面板固件源码目录 |
| `uboot_package` | U-Boot 包名 |
| `uboot_source_dir` | U-Boot 源码目录 |
| `boot_offset_mib` | 启动分区起始偏移 |
| `boot_size_mib` | 启动分区尺寸 |
| `boot_label` | 启动分区卷标 |
| `root_label` | 根分区卷标 |
| `boot_console` | 内核 console |
| `uboot_seek_kib` | U-Boot 写入磁盘的偏移 |

## 机型字段

机型描述位于 `data/devices/`，安装后进入 `/usr/share/keynux/devices/`。

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `id` | 是 | 机型标识，与文件名一致 |
| `name` | 是 | 展示名称，写入 `state` 的 `device.name` |
| `platform` | 是 | 所属平台 id |
| `aliases` | 是 | U-Boot 回退文件名，空格分隔；构建时同时复制到扁平与厂商目录 |
| `match` | 是 | 用竖线或逗号分隔的匹配片段，忽略大小写 |
| `dtb` | 是 | 默认设备树文件名 |
| `dtb_rev6` | 否 | rev6 面板变体设备树，构建时一并收入启动分区 |
| `panel` | 是 | 面板固件 compatible |
| `width` / `height` | 是 | 默认输出尺寸 |
| `swap_xy` | 否 | 实体 X/Y 与内核上报方向相反时设为 `true` |
| `has_stick` | 是 | 是否有模拟摇杆 |
| `pointer_deadzone` | 否 | 指针死区 |
| `pointer_curve` | 否 | 指针指数曲线 |
| `pointer_max_speed` | 否 | 满杆每秒像素数 |

当前四个机型都引用 `platform = allwinner-h700`。

| 机型 | 设备树 | 面板 | 摇杆 | 指针默认值 |
| --- | --- | --- | --- | --- |
| `rg35xx-h` | `sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 有 | 死区 0.14，曲线 1.6，最大 900px/s |
| `rg35xx-plus` | `sun50i-h700-anbernic-rg35xx-plus-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-sp` | `sun50i-h700-anbernic-rg35xx-sp-v2-panel.dtb` | `anbernic,rg35xx-sp-v2-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-2024` | `sun50i-h700-anbernic-rg35xx-2024.dtb` | `anbernic,rg35xx-plus-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |

`rg35xx-2024` 的 `dtb_rev6` 为 `sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dtb`，供 rev6 面板批次使用。默认构建保留基础设备树，引导别名只复制基础设备树，不再用 rev6 覆盖同名文件。

RG35XX 系列中，RG35XX H 配备模拟摇杆；其余机型通过 Select 进入指针模式，用十字键移动指针。`has_stick` 是描述字段，供界面与输入策略读取；当前指针模式由输入层统一处理。

## 引导选择

U-Boot 的 extlinux 实现按以下顺序确定设备树：

1. U-Boot 环境中的 `fdtfile` 指向启动分区内的相对路径，优先使用该文件。
2. 未设置 `fdtfile` 时，按 `${soc}-${board}.dtb` 生成文件名。
3. 每个机型的 `aliases` 列出该机型可能用到的回退文件名，构建时复制成独立文件。

DTB 同时位于 `dtbs/<文件名>` 与 `dtbs/<平台厂商目录>/<文件名>`，因此 `fdtfile` 无论是扁平文件名还是厂商前缀都能命中。FAT32 不支持符号链接，别名使用独立副本。

## 识别顺序

```mermaid
flowchart TB
    ENV["KEYNUX_DEVICE"] -->|已设置| BYID["按 id 加载同名 conf"]
    ENV -->|未设置| DT["读取 keynux-dt-id / model / compatible"]
    DT --> SCAN["扫描 KEYNUX_DEVICE_DIR、/etc/keynux/devices、/usr/share/keynux/devices"]
    SCAN --> BEST["选择命中片段最长的 profile"]
    BEST -->|命中| LOAD["加载机型默认值"]
    BYID --> LOAD
    BEST -->|未命中| FALLBACK["读取 /etc/keynux/device"]
    FALLBACK -->|命中| LOAD
    FALLBACK -->|未命中| GENERIC["通用设备默认值"]
```

`KEYNUX_DEVICE` 用于测试与调试；正式启动按设备树标识识别机型。设备树中的 `keynux-dt-id` 覆盖 `model` 与 `compatible`，因此同一份通用 DTS 也能区分具体机型。

配置优先级从低到高：

```mermaid
flowchart LR
    P["机型 profile"] --> S["/etc/keynux/keynux.conf"]
    S --> U["$XDG_CONFIG_HOME/keynux/keynux.conf"]
    U --> R["运行时配置"]
```

## 构建

```sh
sudo KEYNUX_SRC=/path/to/keynux \
     SIZE_MB=4096 \
     ./image/build-image.sh
```

只有一个平台时可以省略 `PLATFORM`；存在多个平台时必须指定。`DEVICES` 只接受当前平台的机型，逗号分隔；为空时构建该平台的全部机型。输出默认为 `build/keynux-<platform>.img`。

构建脚本校验平台字段完整、分区与引导偏移为整数、卷标长度不超过 FAT 限制，并校验机型 id 唯一、`platform` 可解析、`aliases` 与 `dtb` 非空。启动分区只装配当前平台的机型。

## 新增机型或平台

新增同平台机型：

1. 在 `data/devices/` 新增 `<id>.conf`，填写 `id`、`name`、`platform`、`aliases`、`match`、`dtb`、`panel`、`width`、`height`、`has_stick`。
2. 在平台的内核包中提供对应 DTS 与面板固件，`dtb` 文件名与描述一致。
3. 重新构建镜像，运行 `sh tests/device-profiles.sh` 与 `sh tests/image-build.sh`。
4. 用 `KEYNUX_DEVICE=<id>` 启动合成器，检查 `keynuxctl state` 的 `device` 字段；再在真机上确认 U-Boot 能选中对应 DTB。

新增平台：

1. 在 `data/platforms/` 新增 `<id>.conf`，填写架构、SoC、设备树厂商目录、根文件系统、内核包、分区几何、卷标、console 与引导偏移。
2. 新增该平台的机型描述，全部引用新平台 id。
3. 提供平台的内核、面板与 U-Boot 源码目录，使描述中的路径存在。
4. 构建时设置 `PLATFORM=<id>`。

## 边界

- 共用的是启动分区与根文件系统；引导偏移之前的引导链仍来自目标卡。写入 `KEYNUX_UBOOT` 只适合单板调试，跨平台使用要求该 U-Boot 的 DDR 配置覆盖目标板。
- U-Boot 必须支持 extlinux 与 `FDTDIR`。若厂商引导链只识别固定 `FDT`，需要更新 U-Boot 或改用其支持的启动脚本。
- 设备树选择发生在引导阶段；同一张卡不会在运行时切换 DTB。面板差异由对应机型的 DTB 与 profile 共同决定。
- 平台描述中的 `kernel_package`、`panel_package` 与 `uboot_package` 目前用于构建校验与后续包图拆分，包本身仍由 `packages/` 下的目录构建。
