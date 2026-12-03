# 产品命令行入口

`keynux` 是 Keynux 的用户入口。它把分散在 `keynuxctl`、`keynux-pkg`、`keynux-service`、`keynux-net`、`keynux-easytier`、`keynux-bt`、`keynux-update` 与 `keynux-boot` 的能力收拢到一套命令与一套状态视图，用户不需要记住每个组件的命令名与参数顺序。

## 入口结构

```mermaid
flowchart LR
    USER[用户] --> CLI[keynux]
    CLI --> STATUS[status / about / doctor]
    CLI --> APPS[keynux-pkg]
    CLI --> SERVICE[keynux-service]
    CLI --> NET[keynux-net]
    CLI --> EASYTIER[keynux-easytier]
    CLI --> BT[keynux-bt]
    CLI --> UPDATE[keynux-update]
    CLI --> BOOT[keynux-boot]
    CLI --> CTL[keynuxctl]
    CLI --> GUIDE[keynux-guide]
    STATUS --> PROFILE[平台与机型描述]
    STATUS --> SYSFS[电池、网络与蓝牙状态]
    STATUS --> BOOTFS[启动分区与更新记录]
```

入口只负责分派与展示，不复制底层工具的校验、权限和事务逻辑。软件包安装仍由 `keynux-pkg` 提交给 root 服务，系统更新仍由 `keynux-update` 校验签名并调用启动事务。

## 命令

| 命令 | 作用 |
| --- | --- |
| `keynux` / `keynux status` | 产品总览：版本、机型、平台、内核、网络、蓝牙、电量、存储、服务、更新与桌面状态 |
| `keynux status --plain` | 制表符分隔的状态字段，供脚本与界面读取 |
| `keynux about` | 版本、发行版、平台、机型、架构、内核、运行时间、存储与配置路径 |
| `keynux version` / `keynux --version` | 只输出版本号 |
| `keynux doctor` | 检查平台描述、平台标记、机型描述、启动分区、更新公钥、可用空间、电池、软件包服务、桌面会话与更新命令 |
| `keynux apps ...` | 应用与软件包；无参数时列出应用清单，`list` 与底层 `keynux-pkg apps` 等价 |
| `keynux services ...` | 网络与蓝牙服务；无参数时列出登记表 |
| `keynux network ...` | 无线网络；无参数时查询状态 |
| `keynux tailnet ...` | 异地组网；无参数时查询 Tailscale 状态，`up`、`down`、`ip`、`enable` 转发到 `keynux-tailnet` |
| `keynux easytier ...` | 异地组网；无参数时查询 EasyTier 状态，`config`、`up`、`down`、`ip`、`enable` 转发到 `keynux-easytier` |
| `keynux bluetooth ...` | 蓝牙；无参数时查询状态 |
| `keynux update ...` | 系统更新；无参数时查询当前版本与最近更新 |
| `keynux boot ...` | 启动分区；无参数时查询事务状态 |
| `keynux open <页面>` | 打开设置、应用管理、网络与蓝牙、启动器或电源菜单 |
| `keynux state` | 输出桌面会话状态 JSON，等价于 `keynuxctl state` |
| `keynux power <动作>` | 休眠、重启或关机 |
| `keynux guide` | 打开操作指引 |

`keynux` 同时安装桌面项 `系统`。启动器扫描到该条目后，用终端打开总览页，图形界面与 SSH 会话看到同一套状态。

## 状态视图

总览优先读取系统事实，缺少桌面会话时仍可工作：

- 版本来自 `/usr/share/keynux/version`，缺失时回退到 `pacman -Q keynux-meta`。
- 机型来自 `KEYNUX_DEVICE`、`/etc/keynux/device` 或 `keynuxctl state`，再按 `platform` 字段查找平台描述。
- 电量来自 `/sys/class/power_supply/BAT*`，网络与蓝牙优先调用各自前端，前端不可用时读取 sysfs；蓝牙组件未安装时显示“未安装蓝牙组件”。
- 服务统计来自 `keynux-service --plain list`，只统计登记表内的单元；登记表包含蓝牙，未安装时计入“未安装”。
- 更新状态来自 `/var/lib/keynux/updates/current`，不触发网络请求。
- 桌面状态来自 `keynuxctl state`，显示窗口数与布局，不修改窗口。

`status --plain` 固定输出以下字段，值中不含制表符：

```text
version	0.4.0
device	rg35xx-plus
device_name	Anbernic RG35XX Plus
platform	allwinner-h700
arch	aarch64
kernel	7.2.0
uptime	2 小时 13 分
network	WLAN 已连接：Keynux
bluetooth	BT 1
battery	86%（充电中）
storage	976.6 MiB / 781 MiB 可用
services	1 项运行 / 7 项登记
update	最近更新 0.4.0
desktop	2 个窗口 · 标签布局
```

## 诊断

`keynux doctor` 只读取状态，不写入文件、不启动服务、不调用 pacman。每项检查输出“通过”“警告”或“失败”：

| 检查 | 通过条件 | 失败条件 |
| --- | --- | --- |
| 产品版本 | 版本文件或元包可读 | 无失败，缺失时警告 |
| 平台描述 | 平台 id 对应的描述存在 | 未识别平台或描述缺失 |
| 平台标记 | `/etc/keynux/platform` 与识别结果一致 | 标记与识别结果不一致 |
| 机型描述 | 当前机型 id 有描述文件 | 无失败，缺失时警告 |
| 启动分区 | `/boot/extlinux/extlinux.conf` 可读 | 无失败，缺失时警告 |
| 更新公钥 | 公钥文件可读 | 无失败，缺失时警告 |
| 可用空间 | 不低于 512 MiB | 低于 128 MiB |
| 电池 | 电量不低于 40% 或未放电 | 放电且低于 20% |
| 软件包服务 | `keynux-pkgd` 运行中 | 无失败，未运行时警告 |
| 桌面会话 | `keynuxctl state` 可读 | 无失败，未连接时警告 |
| 更新命令 | `keynux-update` 可执行 | 无失败，未安装时警告 |

退出码：全部通过或有警告时为 0，存在失败项时为 1。警告用于开发机与 SSH 场景，失败表示更新或启动条件不满足。

`keynux doctor --plain` 输出 `level<TAB>label<TAB>detail`，末尾输出 `summary<TAB>通过数<TAB>警告数<TAB>失败数`。

## 路径与测试

运行路径可通过环境变量覆盖，测试与便携环境据此使用临时目录：

| 变量 | 默认值 |
| --- | --- |
| `KEYNUX_ETC_DIR` | `/etc/keynux` |
| `KEYNUX_SHARE_DIR` | `/usr/share/keynux` |
| `KEYNUX_VERSION_FILE` | `$KEYNUX_SHARE_DIR/version` |
| `KEYNUX_PLATFORM_MARKER` | `$KEYNUX_ETC_DIR/platform` |
| `KEYNUX_DEVICE_DIR` | `$KEYNUX_ETC_DIR/devices` |
| `KEYNUX_FALLBACK_DEVICE_DIR` | `$KEYNUX_SHARE_DIR/devices` |
| `KEYNUX_PLATFORM_DIR` | `$KEYNUX_SHARE_DIR/platforms` |
| `KEYNUX_BOOT_DIR` | `/boot` |
| `KEYNUX_POWER_SUPPLY_DIR` | `/sys/class/power_supply` |
| `KEYNUX_UPDATE_STATE` | `/var/lib/keynux/updates` |
| `KEYNUX_DF` | `df` |
| `KEYNUX_SYSTEMCTL` | `systemctl` |
| `KEYNUX_PROFILE_LIB` | `/usr/lib/keynux/device-profile.sh` |

`tests/cli.sh` 用临时描述、伪造的 `df`、`systemctl`、`keynuxctl` 与各前端命令验证 56 项：版本与字段输出、总览文本、关于信息、诊断通过与失败分支、缺少公钥时的警告与退出码、空间不足与低电量判定、子命令转发与选项保留、退出码、帮助与桌面项。

## 打包

`packages/keynux-cli` 安装 `/usr/bin/keynux`、`/usr/lib/keynux/cli/` 下的公共层与状态、诊断模块，以及 `/usr/share/applications/keynux.desktop`。`keynux-system` 元包依赖 `keynux-cli`，镜像构建顺序在系统元包之前安装该包。
