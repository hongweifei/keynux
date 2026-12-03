# 包管理与应用管理

Keynux 的软件安装分为两条通道：应用与普通软件包通过 `keynux-pkgd` 安装和卸载；Keynux 系统与平台核心包通过 `keynux-update` 的离线签名包更新。两条通道都调用 pacman，但入口、权限与校验边界不同。图形应用管理只使用前一条通道，不能绕过系统更新的签名校验。

## 组成

```mermaid
flowchart LR
    UI[应用管理界面<br/>ui_appmgr.c] --> CLIENT[应用管理客户端<br/>appmgr_client.c]
    CLIENT --> CLI[keynux-pkg<br/>命令行客户端]
    CLI -->|Unix 套接字| DAEMON[keynux-pkgd<br/>root 服务]
    DAEMON -->|fork / exec| PACMAN[pacman]
    DAEMON --> STATUS[/run/keynux/pkg.status/]
    DAEMON --> LOG[/var/log/keynux/pkg.log/]
    DAEMON --> CATALOG[/usr/share/keynux/apps/]
    CLIENT -->|每 500ms 读取| STATUS
    UPDATE[keynux-update<br/>离线签名包] -->|独立通道| PACMAN
```

| 组件 | 位置 | 职责 |
| --- | --- | --- |
| 服务 | `src/pkg/pkgd.c` | 接受请求、校验包名、启动 pacman、维护状态与日志 |
| 命令行 | `src/pkg/ctl.c` | `keynux-pkg`，人类可读输出与 `--plain` 制表符输出 |
| 协议与清单 | `src/pkg/pkg_protocol.h`、`src/pkg/common.c` | 行协议、包名校验、`.app` 清单解析与排序 |
| 图形界面 | `src/ui/ui_appmgr.c` | 浏览、筛选、翻页、确认与轮询状态 |
| 界面客户端 | `src/ui/appmgr_client.c` | 读取应用清单与状态文件，校验包名并提交安装或卸载 |
| 状态接口 | `include/keynux/pkg.h` | 路径常量与 `struct kx_pkg_status` |
| systemd | `data/pkg/keynux-pkgd.service` | 开机启动服务，创建运行时与日志目录 |
| 打包 | `packages/keynux-pkg/PKGBUILD` | 单独编译服务与命令行，安装清单与单元 |
| 应用清单 | `data/apps/*.app` | 18 项应用的名称、包名、分类与说明 |

## 服务与权限

`keynux-pkgd` 以 root 运行，只向本地用户组开放控制套接字。默认路径：

| 路径 | 用途 |
| --- | --- |
| `/run/keynux/pkg.sock` | 控制套接字，权限 `0660`，属组 `keynux` |
| `/run/keynux/pkg.status` | 任务状态快照，权限 `0644`，供界面读取 |
| `/var/log/keynux/pkg.log` | pacman 输出与操作日志 |
| `/usr/share/keynux/apps` | `.app` 应用清单目录 |

套接字目录权限为 `0750`。服务启动时创建目录、绑定套接字，并尝试把套接字与目录的属组改为 `keynux`；组不存在时保留 root 属组，服务仍可运行，界面需要以同一用户组访问。

服务单任务串行：已有任务运行时，新的安装、卸载、更新或刷新请求返回错误。任务在子进程中执行，标准输出与标准错误写入日志；主循环每 200 毫秒检查一次 `waitpid(WNOHANG)`，任务结束后更新状态与包数量。

systemd 单元限制 `ProtectHome`、`PrivateTmp` 与 `NoNewPrivileges`，保留 `/usr` 写入能力以允许 pacman 安装文件。`RuntimeDirectory` 与 `LogsDirectory` 由 systemd 创建，服务退出后运行时目录清理，日志目录保留。

## 协议

请求是单行文本，命令与参数用制表符分隔。响应以 `OK\n` 开始，后接负载，以 `END\n` 结束；错误响应是一行 `ERR\t消息\n`。负载中的字段用制表符分隔，字段内的制表符与换行会被清理。

| 命令 | 参数 | 负载 |
| --- | --- | --- |
| `STATUS` | 无 | `key=value` 行：状态、动作、消息、时间、包数、可升级数、磁盘、电量与电池状态 |
| `APPS` | 无 | `id	name	package	version	installed	comment	category	requires` |
| `INSTALLED` | 无 | `package	version` |
| `SEARCH` | 关键词 | `repo	name	version	installed	comment` |
| `INSTALL` | 1–16 个包名 | 提交成功时返回任务描述 |
| `REMOVE` | 1–16 个包名 | 提交成功时返回任务描述 |
| `UPGRADE` | 0–16 个包名 | 省略包名时更新全部已安装的应用清单包 |
| `SYNC` | 无 | 提交仓库索引刷新 |
| `LOG` | 无 | 最近 32 行日志 |

`APPS` 的 `version` 字段允许为空，表示未安装。客户端解析时保留空字段，不能用会合并连续分隔符的分词函数。

状态文件字段与 `STATUS` 一致：

```
state=idle|running|failed
action=安装|卸载|更新|刷新
message=人类可读消息
updated=YYYY-MM-DDTHH:MM:SS
packages=已安装包数
upgradable=可升级包数
disk=可用空间 MiB
battery=电量百分比，-1 表示无电池
batteryState=Charging|Discharging|Full|...
```

## 校验与保护

服务在启动 pacman 前完成以下检查：

| 检查 | 规则 |
| --- | --- |
| 包名 | 只允许字母、数字与 `@ . _ + -`，首字符为字母、数字、`@` 或 `_`，长度不超过 63 |
| 仓库存在 | 安装前执行 `pacman -Si -- 包名`，不存在则拒绝 |
| 清单范围 | 卸载只允许 `.app` 清单中的包 |
| 核心保护 | `keynux-*`、`linux-keynux`、`wlroots-0.20`、`pacman`、`systemd`、`seatd`、`sudo`、`polkit` 拒绝安装、卸载与更新 |
| 电量 | 低于 20% 且处于放电状态时拒绝安装与卸载 |
| 磁盘 | `/var` 可用空间低于 256 MiB 时拒绝 |
| 参数注入 | 包名不允许以 `-` 开头，pacman 参数由服务固定拼接 |

`--allow-unprivileged` 与 `--skip-preflight` 只用于测试，生产单元不传入。`--socket`、`--status`、`--log`、`--catalog` 与 `--pacman` 用于隔离测试环境。

核心保护覆盖 Keynux 组件与平台底层包，不覆盖应用依赖解析产生的共享库更新。系统核心更新仍以 `keynux-update` 的签名清单为准。

## 命令行

```sh
keynux-pkg status
keynux-pkg apps
keynux-pkg installed
keynux-pkg search firefox
keynux-pkg install firefox
keynux-pkg remove firefox
keynux-pkg upgrade
keynux-pkg upgrade tailscale easytier
keynux-pkg refresh
keynux-pkg log

keynux-pkg --plain apps
keynux-pkg --no-wait install firefox
keynux-pkg --socket /run/keynux/pkg.sock status
```

默认情况下，`install`、`remove`、`upgrade` 与 `refresh` 提交后每 500 毫秒查询状态，直到任务结束；失败时返回退出码 1。`install` 与 `upgrade` 使用 `pacman -Sy`，在同一事务内先刷新仓库索引再取包，确保安装与更新得到仓库当前版本。`upgrade` 省略包名时收集应用清单中已安装的包，一次最多 16 个；超出时按包名分组更新。`--no-wait` 只提交任务，供图形界面使用。选项写在命令之前。

`status` 把 `running`、`failed`、`idle` 显示为“运行中”“失败”“空闲”；`apps` 显示应用名、包名与版本或“未安装”；`search` 显示包名、仓库、版本与说明。

## 应用清单

每个 `.app` 文件是 `key=value` 文本：

```
id=firefox
name=Firefox 浏览器
package=firefox
comment=网页浏览器
category=网络
order=100
```

字段含义：

| 字段 | 用途 |
| --- | --- |
| `id` | 界面内稳定标识；缺省时使用文件名 |
| `name` | 显示名称 |
| `package` | pacman 包名，必须通过包名校验 |
| `requires` | 安装时一并安装的附加包，空格分隔；卸载时不单独移除，交给 `pacman -Rns` 清理 |
| `comment` | 一句话说明 |
| `category` | 分类，决定列表分组顺序 |
| `order` | 同分类内的显式顺序；缺省为 1000，数值小的排在前面 |

首批清单为 Firefox、Thunderbird、mpv、VLC、Kodi、GIMP、LibreOffice、htop、Moonlight、Tailscale、EasyTier、蓝牙、PortMaster、OldBits Hub、Samba、VNC、DLNA 与 RetroArch。清单按分类、`order` 与显示名称排序；分类顺序为增强、网络、影音、图形、办公、工具、游戏、开发、系统、其他。

“增强”分类收录不进入基础镜像的应用：Tailscale、EasyTier、Moonlight、蓝牙、Samba、VNC 与 DLNA 分别使用 `order=10`、`20`、`30`、`40`、`50`、`60`、`70`，保证 `tailnet` 始终排在 `easytier` 前面。基础镜像只保留系统运行必需的组件，这七个包由用户在应用管理中按需安装；Moonlight 通过 `requires=qt6-wayland` 一并安装 Wayland 平台插件。蓝牙使用 `bluez-keynux` 包，安装时带入 `bluez`、`bluez-utils`、控制器配置、UHID 模块与服务启用链接；卸载时一并移除。Samba、VNC 与 DLNA 分别使用 `samba-keynux`、`wayvnc-keynux`、`minidlna-keynux`，安装时带入官方包并提供 Keynux 配置与 systemd 单元。安装时从当前软件仓库取得版本，后续通过 `keynux-pkg upgrade` 或界面“更新”入口升级。

“游戏”分类收录 RetroArch、PortMaster 与 OldBits Hub，分别使用 `order=30`、`40`、`50`。RetroArch 使用 `retroarch-keynux` 元包，依赖前端、九个 libretro 核心与三套界面资产；元包自带八个核心信息文件并替代 `libretro-core-info`，PS1 核心自带信息文件，避免同名文件冲突。基础镜像不安装这些包。PortMaster 与 OldBits Hub 通过本地 `[keynux]` 仓库提供集成包，包内只有启动器、桌面项与官方发行包下载器，不包含游戏移植运行库或闭源程序本体。用户在应用管理安装后，`post_install` 从官方渠道下载发行包；下载失败时包仍保持已安装，首次启动会重试。PortMaster 运行在 `/roms/ports/PortMaster`，OldBits Hub 运行在 `/roms/ports/oldbits-hub`，游戏放在 `/roms/oldbits`。两个包声明依赖 Python 3；基础镜像已通过 `gdb`、`meson` 等开发包包含 Python，安装这两个应用通常不会新增 Python。PortMaster 另外依赖 `sdl2-compat`（提供 SDL2 ABI）、SDL2_image、SDL2_ttf 与 SDL2_mixer，这些 SDL 依赖只在安装该应用时进入系统。

新增应用只需放入 `.app` 文件并重新打包 `keynux-pkg`。卸载权限以清单为准，清单之外的包不会被图形界面删除。

## 图形应用管理

入口有两个：启动器内置“应用管理”，设置中心第 8 行“应用管理”。界面是覆盖在桌面上的全屏页面，与设置中心共用覆盖层 surface；从设置进入时按 B 返回设置，从启动器进入时按 B 返回启动器。

| 操作 | 行为 |
| --- | --- |
| 上/下 | 在当前页移动焦点，越过边界时翻页 |
| 左/右 | 在当前页移动焦点 |
| L1 / R1 | 上一页 / 下一页 |
| A | 打开安装或卸载确认框；确认框内 A 提交任务 |
| START | 打开“更新可选功能”确认框；确认后更新全部已安装的应用清单包 |
| B | 关闭确认框；列表页返回来源页面 |
| X | 刷新软件仓库索引；任务结束后重新读取应用清单 |
| Y | 在“全部”与“已安装”之间切换 |

列表每页 5 行，最多 64 项。已安装项显示版本与“卸载”，未安装项显示“安装”。确认框覆盖全屏并拦截指针，避免误触底层列表。

任务提交后，界面不等待命令返回，而是每 500 毫秒读取状态文件。状态从 `running` 回到 `idle` 或 `failed` 时刷新清单并提示结果；超过 5 秒没有状态更新时提示服务未响应。任务期间再次按 A、START、X 或 Y 会提示任务仍在进行。

界面只通过 `keynux-pkg` 与服务通信，不直接调用 pacman，也不持有 root。服务不可用时，列表显示错误，按 X 重试。

## 打包与启动

`packages/keynux-pkg/PKGBUILD` 使用宿主的 `cc` 单独编译两个可执行文件：

```
/usr/lib/keynux/keynux-pkgd
/usr/bin/keynux-pkg
```

同一包安装 `keynux-pkgd.service` 与 `data/apps/*.app`。`keynux-meta` 依赖 `keynux-pkg`，镜像构建列表包含该包，并在构建阶段 `systemctl enable keynux-pkgd`。`keynux.service` 通过 `Wants` 与 `After` 依赖软件包服务，服务启动失败时图形会话仍可进入，应用管理显示不可用。

镜像构建把 `portmaster`、`oldbits-hub`、`bluez-keynux`、`samba-keynux`、`wayvnc-keynux`、`minidlna-keynux` 与 `retroarch-keynux` 的 `makepkg` 产物写入 `/var/lib/keynux/repo`，通过 `repo-add` 生成本地仓库，并在 `/etc/pacman.conf` 登记 `[keynux]`。这些包不执行 `pacman -U`，因此基础镜像只有仓库元数据，没有启动器、蓝牙组件、文件共享、远程桌面、媒体共享、模拟器前端与核心以及游戏移植运行库；Python 由基础镜像的开发包提供，SDL、BlueZ、Samba、WayVNC、MiniDLNA、RetroArch 与 libretro 依赖不进入基础镜像。应用管理安装时由 pacman 解析依赖并取包。构建 `retroarch-keynux` 前临时安装 `libretro-core-info`，供元包复制八个核心信息文件，打包后立即卸载，基础镜像不保留该包。`remove_optional_features()` 会在复用旧 rootfs 时删除可选包及其已下载内容，并清理测试安装可能留下的 SDL 依赖、蓝牙配对状态、Samba 共享配置与状态、VNC 单元、MiniDLNA 配置与缓存、RetroArch 配置与核心目录，保证输出镜像保持基础状态。

## 验收

`tests/package-manager.sh` 使用伪造 pacman 与临时清单验证服务，不修改宿主包数据库。覆盖 26 项：

- 套接字就绪与初始状态；
- 清单读取、分类与 `order` 顺序、未安装标记；
- 安装落地、安装前刷新索引、单次 16 个包、卸载移除与日志记录；
- 全部更新、按包名更新、更新前刷新索引，以及未安装包与核心包的更新拒绝；
- 核心包、非清单包、非法包名与仓库缺失的拒绝；
- 并发任务拒绝与慢任务回收；
- 搜索、刷新与服务停止后的连接失败。

QEMU 冒烟新增 8 项应用管理断言：设置中心行数为 9（新增“网络与蓝牙”行）；应用管理打开、初始焦点、返回启动器、关闭后启动器可见；设置第 8 行打开应用管理、从应用管理返回设置中心、设置中心返回启动器。界面截图验证了应用列表的两页布局、已安装与未安装状态，以及安装确认框的全屏覆盖与按钮布局。

## 当前边界

- 真实镜像中的 pacman 安装与卸载已在构建 rootfs 的 chroot 内验证；H700 真机上的安装、下载与启动仍待复核。
- 套接字属组在真实镜像中的生效情况需要以 `keynux` 组启动后复核。
- 安装与更新依赖网络与已同步的 pacman 数据库；首次使用前需要配置网络并执行 `keynux-pkg refresh`。
- 服务一次最多处理 16 个包；图形界面一次只提交一个安装或卸载，更新入口一次提交全部已安装的应用清单包。
- 更新入口只处理应用清单中的包，`keynux-*`、`linux-keynux`、`wlroots-0.20`、`pacman`、`systemd`、`seatd`、`sudo`、`polkit` 由核心保护拒绝。可选功能的依赖解析可能更新共享库，核心组件本身仍以 `keynux-update` 的签名清单为准。
