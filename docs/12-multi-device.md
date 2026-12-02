# 多机型与多平台支持

Keynux 的首发平台是 Allwinner H700，当前覆盖 RG35XX H、RG35XX Plus、RG35XX SP 与 RG35XX 2024。镜像装配层按机型描述工作，不依赖 H700 名称：描述文件提供 SoC、设备树厂商目录、DTB 文件名与 U-Boot 回退别名，构建脚本遍历描述完成装配。

```mermaid
flowchart TB
    CONF["data/devices/*.conf<br/>soc / vendor / dtb / aliases"] --> DTB["启动分区 dtbs/<br/>含厂商子目录"]
    CONF --> PKG["keynux-devices<br/>/usr/share/keynux/devices/"]
    UBOOT["U-Boot<br/>extlinux FDTDIR /dtbs"] --> DTB
    DTB --> KERNEL["Image + 当前机型 DTB"]
    KERNEL --> DETECT["读取 keynux-dt-id / model / compatible"]
    PKG --> DETECT
    DETECT --> CFG["机型默认值<br/>摇杆、指针、面板参数"]
```

把镜像写入目标卡并保留前 8MiB 后，启动分区和根文件系统无需按机型修改；前 8MiB 的引导链保持目标卡原有内容。构建时显式提供 `KEYNUX_UBOOT` 才会写入引导链。

## 镜像布局

| 位置 | 内容 |
| --- | --- |
| 0–8MiB | 目标卡原有的引导链；H700 平台为 Allwinner boot0 与 U-Boot |
| p1 `KEYNUX_BOOT` | `Image`、`extlinux/extlinux.conf`、全部机型的 `dtbs/` 与厂商子目录 |
| p2 `KEYNUX_ROOT` | 完整根文件系统与 `/usr/share/keynux/devices/*.conf` |

p1 在运行时通过 `/etc/fstab` 挂载到 `/boot`，由 `keynux-boot` 在系统更新中维护。同一个启动分区包含全部机型的设备树，镜像布局不随机型变化。

`extlinux.conf` 使用 `FDTDIR /dtbs`，不固定单个 `FDT`：

```
LABEL keynux
  LINUX /Image
  FDTDIR /dtbs
  APPEND root=PARTUUID=<分区 UUID> rw rootwait quiet loglevel=4 console=tty1
```

镜像不写 `/etc/keynux/device`。该文件仍可用于调试时强制指定机型，正式启动以设备树标识为准。

## 机型描述

描述文件位于 `data/devices/`，安装后进入 `/usr/share/keynux/devices/`。当前四个机型都使用 `soc = sun50i-h700` 与 `vendor = allwinner`。

| 机型 | 设备树 | 面板 | 摇杆 | 指针默认值 |
| --- | --- | --- | --- | --- |
| `rg35xx-h` | `sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 有 | 死区 0.14，曲线 1.6，最大 900px/s |
| `rg35xx-plus` | `sun50i-h700-anbernic-rg35xx-plus-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-sp` | `sun50i-h700-anbernic-rg35xx-sp-v2-panel.dtb` | `anbernic,rg35xx-sp-v2-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-2024` | `sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |

RG35XX 系列中，RG35XX H 配备模拟摇杆；其余机型通过 Select 进入指针模式，用十字键移动指针。`has_stick` 是描述字段，供界面与输入策略读取；当前指针模式由输入层统一处理。

## 字段

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `id` | 是 | 机型标识，与文件名一致 |
| `name` | 是 | 展示名称，写入 `state` 的 `device.name` |
| `soc` | 是 | SoC 标识，用于平台归类与 U-Boot 回退命名参考 |
| `vendor` | 是 | 设备树厂商子目录，当前为 `allwinner`；构建时复制到 `dtbs/<vendor>/` |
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

构建脚本不解释 `soc` 与 `aliases` 的具体命名，只按描述复制文件。当前发布包含 rev6 与 SP v2 面板设备树，四个机型的 `dtb` 与 `dtb_rev6` 指向同一文件。引入基线面板时，把基线设备树写入 `dtb` 即可。

## 引导选择

U-Boot 的 extlinux 实现按以下顺序确定设备树：

1. U-Boot 环境中的 `fdtfile` 指向启动分区内的相对路径，优先使用该文件。
2. 未设置 `fdtfile` 时，按 `${soc}-${board}.dtb` 生成文件名。
3. 每个 profile 的 `aliases` 列出该机型可能用到的回退文件名，构建时复制成独立文件。

DTB 同时位于 `dtbs/<文件名>` 与 `dtbs/<vendor>/<文件名>`，因此 `fdtfile` 无论是扁平文件名还是厂商前缀都能命中。FAT32 不支持符号链接，别名使用独立副本。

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

默认构建 `data/devices/*.conf` 中的全部机型，输出 `build/keynux-multi.img`。调试单个机型时设置 `DEVICES=rg35xx-plus`；多个机型用逗号分隔。构建脚本会校验机型 id 唯一、每个描述都有 `soc`、`vendor`、`aliases` 与 `dtb`，并检查 `keynux-devices` 已安装对应描述。

## 新增机型或平台

1. 在 `data/devices/` 新增 `<id>.conf`，填写 `id`、`name`、`soc`、`vendor`、`aliases`、`match`、`dtb`、`panel`、`width`、`height`、`has_stick`。
2. 在内核包中提供对应 DTS 与面板固件，`dtb` 文件名与描述一致；构建脚本从 `/usr/lib/modules` 或 `/boot` 查找。
3. 重新构建镜像。构建脚本按目录发现机型，不需要机型白名单，也不需要修改 `image/boot-files.sh`。
4. 运行 `sh tests/device-profiles.sh` 与 `sh tests/image-build.sh`，确认字段、DTB 收集、厂商目录、启动别名与 `FDTDIR` 配置。
5. 用 `KEYNUX_DEVICE=<id>` 启动合成器，检查 `keynuxctl state` 的 `device` 字段；再在真机上确认 U-Boot 能选中对应 DTB。

同一 CPU 架构的新 SoC 复用现有镜像构建链。跨架构平台需要替换 Arch Linux ARM 根文件系统与内核包，机型描述、启动分区布局和运行时识别流程保持不变。

## 边界

- 共用的是启动分区与根文件系统；前 8MiB 的引导链仍来自目标卡。写入 `KEYNUX_UBOOT` 只适合单板调试，跨平台使用要求该 U-Boot 的 DDR 配置覆盖目标板。
- U-Boot 必须支持 extlinux 与 `FDTDIR`。若厂商引导链只识别固定 `FDT`，需要更新 U-Boot 或改用其支持的启动脚本。
- 设备树选择发生在引导阶段；同一张卡不会在运行时切换 DTB。面板差异由对应机型的 DTB 与 profile 共同决定。
