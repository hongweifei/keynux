# 多机型支持

Keynux 把机型差异集中到 `/etc/keynux/devices/*.conf`。合成器启动时识别当前设备，先应用机型默认值，再叠加系统配置与用户配置。新增机型时增加描述文件、设备树与面板固件，运行时通过描述文件适配。

## 机型描述

仓库内的描述文件位于 `data/devices/`，安装后进入 `/usr/share/keynux/devices/`，镜像构建时选中的机型同时写入 `/etc/keynux/devices/` 与 `/etc/keynux/device`。

| 机型 | 设备树 | 面板 | 摇杆 | 指针默认值 |
| --- | --- | --- | --- | --- |
| `rg35xx-h` | `sun50i-h700-anbernic-rg35xx-h-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 有 | 死区 0.14，曲线 1.6，最大 900px/s |
| `rg35xx-plus` | `sun50i-h700-anbernic-rg35xx-plus-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-sp` | `sun50i-h700-anbernic-rg35xx-sp-v2-panel.dtb` | `anbernic,rg35xx-sp-v2-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |
| `rg35xx-2024` | `sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dtb` | `anbernic,rg35xx-plus-rev6-panel` | 无 | 死区 0.22，曲线 1.8，最大 760px/s |

RG35XX 系列中，RG35XX H 配备模拟摇杆；其余机型通过 Select 进入指针模式，用十字键移动指针。`has_stick` 是描述字段，供界面与后续输入策略读取；当前指针模式仍由输入层统一处理。

## 字段

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `id` | 是 | 机型标识，与文件名一致 |
| `name` | 是 | 展示名称，写入 `state` 的 `device.name` |
| `match` | 是 | 用竖线或逗号分隔的匹配片段，忽略大小写 |
| `dtb` | 是 | 默认设备树文件名 |
| `dtb_rev6` | 否 | `PANEL_VARIANT=rev6` 时使用的设备树 |
| `panel` | 是 | 面板固件 compatible |
| `width` / `height` | 是 | 默认输出尺寸 |
| `swap_xy` | 否 | 实体 X/Y 与内核上报方向相反时设为 `true` |
| `has_stick` | 是 | 是否有模拟摇杆 |
| `pointer_deadzone` | 否 | 指针死区 |
| `pointer_curve` | 否 | 指针指数曲线 |
| `pointer_max_speed` | 否 | 满杆每秒像素数 |

当前发布包含 rev6 与 SP v2 面板设备树，四个机型的 `dtb` 与 `dtb_rev6` 指向同一文件。引入基线面板时，把基线设备树写入 `dtb` 即可。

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
    FALLBACK -->|未命中| GENERIC["通用 H700 默认值"]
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
sudo DEVICE=rg35xx-plus \
     KEYNUX_SRC=/path/to/keynux \
     SIZE_MB=4096 \
     ./image/build-image.sh
```

`DEVICE` 决定加载哪个描述文件、把哪个 profile 写入镜像，以及默认设备树。`PANEL_VARIANT=rev6` 选择 `dtb_rev6`；`KEYNUX_DTB` 可覆盖描述文件中的设备树，用于新 PCB 验证。

## 新增机型

1. 在 `data/devices/` 新增 `<id>.conf`，至少填写 `id`、`name`、`match`、`dtb`、`panel`、`width`、`height`、`has_stick`。
2. 在内核包中提供对应 DTS 与面板固件，文件名与描述一致。
3. 在 `image/build-image.sh` 的 `case "$DEVICE"` 中加入新机型。
4. 运行 `sh tests/device-profiles.sh`，确认字段、设备树源与面板固件都存在。
5. 用 `KEYNUX_DEVICE=<id>` 启动合成器，检查 `keynuxctl state` 的 `device` 字段。
