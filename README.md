# Keynux

面向按键式小型 ARM 设备的 Arch Linux 发行版。系统以 wlroots 合成器为桌面核心，在 640x480 的掌机屏幕上提供可平铺、多窗口的掌上 Linux 工作台。

目标机型为首发平台全志 H700（Anbernic RG35XX Plus / H / SP / 2024）。平台描述携带 SoC、设备树厂商目录、根文件系统、内核包与启动链参数，机型描述只保留 DTB、面板与输入差异；新增机型或平台只需补充对应描述与设备树。

## 当前状态

| 模块 | 状态 | 说明 |
| --- | --- | --- |
| keynux-wm 合成器 | 已实现，可编译运行 | wlroots 0.20.2，标签布局、XWayland、缩放、LVGL 统一桌面、IPC |
| keynux-input 交互层 | 已实现，可编译运行 | evdev 手柄、实体键盘鼠标、虚拟指针、和弦热键、屏幕键盘管理 |
| 会话与启动器 | 已实现 | 环境注入、9 个首批应用画像、统一 `keynux-launch` 包装与 systemd 单元 |
| 游戏库与 RetroArch | 游戏库已实现，RetroArch 可选增强 | ROM 扫描、扩展名到核心映射、启动器游戏页与退出返回；RetroArch 与九个 libretro 核心由应用管理安装 |
| 图形化设置中心 | 已实现 | 布局、缩放、指针加速曲线、交换 X/Y 键与长按阈值；即时生效并保存到用户配置 |
| 产品化入口 | 已实现 | `keynux` 统一状态、诊断与组件子命令，启动器提供“系统”桌面项；`keynux doctor` 检查平台、启动、更新与运行条件 |
| 包管理与应用管理 | 已实现，QEMU 验证界面 | root 软件包服务、`keynux-pkg` 命令行、18 项应用清单与图形应用管理；系统核心更新仍由 `keynux-update` 的离线签名包负责 |
| 电源管理 | 已实现 | 电池与充电状态、顶栏电量、电源键菜单、合盖休眠、低电量提示与自动关机；QEMU 以伪造 sysfs 与预览模式验证 |
| 内存交换 | 已实现，QEMU 验证 | 默认 zram（50% 内存、zstd、优先级 100）与 512 MiB 交换文件（优先级 10），服务在图形会话前启动 |
| 网络服务管理 | 已实现，QEMU 验证界面 | 设置中心与 `keynux-service` 共享登记表，管理 SSH、Samba、VNC、DLNA、Tailscale、EasyTier 与蓝牙的运行状态与开机自启；SSH 默认关闭 |
| 游戏串流 | 可选增强 | Moonlight Qt 与 Qt 6 Wayland 归入“增强”分类，由用户在应用管理中安装；应用清单提供入口，640x480 画像与 Sunshine 配对流程见 `docs/20-streaming.md` |
| 异地组网 | 可选增强 | Tailscale 与 EasyTier 归入“增强”分类，由用户按需安装；网络服务页分别管理守护进程，启动器提供两个“异地组网”入口，`keynux tailnet` 与 `keynux easytier` 完成登录或配置、状态和地址查看；见 `docs/21-netmesh.md` |
| 蓝牙 | 可选增强 | `bluez-keynux` 归入“增强”分类，安装时带入 BlueZ、控制器配置、UHID 与 `keynux-bt`；设置中心“网络与蓝牙”页管理服务状态与开机自启，未安装时显示包名；`keynux bluetooth` 提供扫描、配对、连接与状态查询 |
| 中文输入 | 已实现，QEMU 验证 | 合成器内桥接 `text-input-v3` 与 `input-method-v2`，fcitx5 随镜像启动；中文提交已在 foot 中落地，候选窗真机待验证 |
| 多机型支持 | 已实现 | 平台描述负责架构、根文件系统、内核包、分区几何与引导链参数，机型描述只保留 DTB、面板与输入差异；运行时按 `keynux-dt-id` 加载机型参数 |
| 系统更新 | 已实现 | 离线签名包校验、机型过滤、p1 启动分区事务、pacman 单事务安装、`/etc/keynux` 备份与缓存回退 |
| 打包与镜像脚本 | 已实现 | 按平台生成统一镜像，输出 `keynux-<platform>.img`；分区几何、卷标、console 与引导偏移来自平台描述 |
| H700 内屏显示 | 早期批次已验证 | 内屏已在早期机器直接点亮；rev6、SP v2 等面板变体与上游合入待完成，见 `docs/04-build-and-flash.md` |
| 界面验证 | 无头环境通过 | 640x480 与 1280x720 的首页、顶栏、启动器、游戏库、设置中心与窗口截图均已验证；电源顶栏与电源菜单在 640x480 下单独验证 |

## 设计要点

1. **按键输入**：左摇杆驱动虚拟指针（死区与指数曲线），R1/R2 映射左右键；Select+Start 打开 wvkbd；L1 组合键完成窗口切换、关闭与启动器操作。USB 与蓝牙键盘鼠标经 libinput 热插拔接入，实体鼠标直接驱动光标、点击、滚轮与窗口拖拽，实体键盘提供布局配置与桌面快捷键。
2. **标签式窗口模型**：新窗口占满工作区成为新标签，L1+方向键即时切换；28px 顶栏常驻，内屏工作区为 640x452，外接 720p 为 1280x692。
3. **统一渲染**：桌面界面全部由 LVGL 9.3 绘制，FreeType 加载 `KeynuxSans.otf`（Noto Sans CJK 子集）；顶栏、首页与启动器共用一套布局和基线，字形与垂直位置由字体统一提供。内屏字号为 12/16/24/40px，720p 输出按 1.5 倍使用 18/24/36/60px。
4. **尺寸适配**：客户端按 640x480 布局；对未声明尺寸约束的旧程序，合成器将表面渲染到离屏缓冲，再等比缩放（`fit`）或拉伸至全屏（`stretch`）。
5. **旧程序兼容**：启动时加载 XWayland，启动器把外部应用交给 `keynux-launch`，按 `.desktop` 命令、终端命令或 `X-Keynux-Profile` 加载画像并注入缩放与后端环境。
6. **设置持久化**：设置中心直接修改运行时配置并立即应用，写入 `$XDG_CONFIG_HOME/keynux/keynux.conf` 或 `~/.config/keynux/keynux.conf`；启动时先读系统配置，再用用户配置覆盖。
7. **本地游戏库**：扫描 `/roms` 与 `~/roms`，按扩展名匹配 libretro 核心；选中游戏后经 `keynux-launch` 启动 RetroArch，退出后回到游戏库。RetroArch 与核心由应用管理按需安装，核心缺失时保留条目并提示。
8. **平台与机型描述**：`data/platforms/*.conf` 保存架构、SoC、设备树厂商目录、根文件系统、内核包、启动分区几何、卷标、console 与 U-Boot 偏移；`data/devices/*.conf` 通过 `platform` 引用平台，只保存 DTB、U-Boot 回退别名、面板、是否带摇杆、默认分辨率与指针参数。构建时按平台装配 DTB，U-Boot 按 `FDTDIR /dtbs` 选择设备树，之后按设备树标识应用 profile，再叠加系统与用户配置。
9. **离线更新**：`keynux-update` 校验 manifest 签名与每个包的 SHA-256，按 `devices` 过滤机型；安装前由 `keynux-boot begin` 备份 `/boot` 与当前模块，安装后规范化 DTB、校验 `extlinux.conf` 并提交。旧包缓存、`/etc/keynux` 与启动分区备份支持回退，未完成事务由开机服务恢复。
10. **包管理与应用管理**：`keynux-pkgd` 以 root 运行，向用户组开放的 Unix 套接字提供安装、卸载、更新、搜索与刷新；`keynux-pkg` 是命令行客户端，应用管理页读取同一清单并提交任务。服务只接受合法包名与清单内应用，保护 Keynux 与平台核心包；系统核心更新继续由 `keynux-update` 的离线签名包完成。
11. **电源管理**：`kx_power` 读取 `/sys/class/power_supply`，顶栏显示电量与充电标记；电源键打开休眠/重启/关机菜单，合盖延时休眠，低电量提示并在临界值关机。系统动作经 logind 与 polkit 规则执行，合成器不持有 root。
12. **中文输入**：合成器把客户端的 `zwp_text_input_v3` 与输入法的 `zwp_input_method_v2` 直接桥接，输入法候选窗进入独立场景层；`fcitx5` 由 `ime_command` 随会话启动，默认拼音，键盘抓取期间物理按键转发给输入法。
13. **内存交换**：`keynux-swap.service` 在图形会话前启用 zram 与低优先级交换文件；zram 按内存比例分配并使用 zstd，交换文件仅在 zram 用尽后承担换出。
14. **网络服务管理**：`data/network/services.conf` 登记首批网络服务，`keynux-service` 查询状态并通过 `sudo -n systemctl` 启停与设置开机自启；设置中心第 9 行提供图形入口，只操作登记表内的单元。
15. **系统包拆分**：`keynux-system` 作为元包，启动、网络、服务、电源、交换、更新与机型描述分别由职责更窄的包提供；组件包替换旧单体包，镜像构建与离线更新清单按拆包后的顺序处理。
16. **产品化入口**：`keynux` 把版本、机型、平台、网络、电量、存储、服务、更新与桌面状态汇总为一页总览，`keynux doctor` 给出可执行的检查结论；底层能力仍由各自命令负责。入口不复制系统更新的签名校验与软件包服务的事务逻辑，只做分派与展示。启动器通过 `keynux.desktop` 提供“系统”入口，SSH 会话使用同一套命令。
17. **游戏串流**：Moonlight Qt 与 Qt 6 Wayland 不进入基础镜像，用户在“应用管理”的“增强”分类安装后，启动器列出 Moonlight；`moonlight.conf` 画像固定 640x480 下的 Qt 缩放与 SDL Wayland 输出，配对与串流由 Moonlight 自己管理，Keynux 不介入视频解码与输入转发。
18. **异地组网**：Tailscale 与 EasyTier 不进入基础镜像，用户在“应用管理”的“增强”分类按需安装；安装后作为两个网络服务登记项，由设置中心分别启停与设置开机自启。`keynux-tailnet` 封装 Tailscale 登录、地址查询与断开，`keynux-easytier` 封装 EasyTier 网络名称与密码写入、地址查询与断开，启动器提供两个终端入口。两端加入同一虚拟网络后，Moonlight 用 PC 在该网络中的地址手动添加主机，不依赖公网 IP 或路由器端口映射。
19. **蓝牙**：`bluez-keynux` 不进入基础镜像，用户在“应用管理”的“增强”分类安装；包内只有前端、控制器配置、UHID 模块与服务启用链接，依赖由 pacman 解析。设置中心“网络与蓝牙”页显示未安装状态与包名，安装后可启停服务与设置开机自启；`keynux-bt` 负责扫描、配对、连接、断开与状态查询，顶栏只在组件与控制器都存在时显示 BT。
20. **文件共享、远程桌面与媒体共享**：Samba、VNC、DLNA 不进入基础镜像，分别由 `samba-keynux`、`wayvnc-keynux`、`minidlna-keynux` 提供 Keynux 配置与 systemd 单元。Samba 共享当前用户目录并要求 Samba 密码；WayVNC 只监听 `127.0.0.1:5900`，通过 SSH 隧道访问；MiniDLNA 只索引 `/roms`。三项在设置中心“网络与蓝牙”页显示状态，可启停与设置开机自启。
21. **模拟器核心**：RetroArch 与九个 libretro 核心不进入基础镜像，应用管理的“RetroArch 与核心”安装 `retroarch-keynux` 元包；元包依赖前端、九个核心与三套界面资产，并自带八个核心信息文件替代 `libretro-core-info`。游戏库按扩展名映射核心，街机 `zip` 使用 MAME 核心。

## 目录结构

```
src/                合成器与 keynuxctl（C11 + wlroots 0.20）
  core/             生命周期、焦点、输出、配置、电源、截图
  input/            Wayland seat、手柄 evdev 后端与按键语义
  shell/            XDG/XWayland、layer-shell、窗口、布局、缩放、游戏模式
  ui/               LVGL 顶栏、首页、启动器、游戏库、设置中心、电源菜单、公共界面设施与 .desktop 扫描
  pkg/              root 软件包服务、协议与 keynux-pkg 命令行
  ipc/              控制套接字、请求解析、状态序列化、命令分发与 keynuxctl
  util/             文本缓冲区与 JSON 字符串转义
include/keynux/     按领域拆分的模块接口
data/session/       会话脚本、配置、应用画像、应用专用配置、systemd 单元
data/cli/           产品命令行入口：总览、诊断与组件子命令
data/network/       蓝牙与 iwd 配置、Tailscale 与 EasyTier 命令、服务登记表与 keynux-service
data/services/      Samba、VNC、DLNA 的服务配置与 systemd 单元
data/power/         logind 电源键策略与 polkit 规则
data/swap/          zram 与磁盘交换配置、启动脚本与 systemd 单元
data/platforms/     平台描述：架构、根文件系统、内核包、分区几何、卷标与引导链偏移
data/devices/       机型描述：DTB、面板、摇杆、分辨率与指针参数
data/update/        离线更新命令与 manifest 示例
data/boot/          启动分区事务、字段解析库与开机恢复单元
data/apps/          应用清单（.app）
data/pkg/           软件包服务 systemd 单元
third_party/        LVGL 9.3 源码与 lv_conf.h
packages/           wlroots-0.20、Keynux 组件与 keynux-pkg 包
image/              aarch64 镜像构建脚本
docs/               架构、代码组织、输入、窗口模型、构建、兼容性、路线图
```

## 快速开始（在桌面 Linux 上验证）

```sh
# 依赖：wlroots 0.20 开发包、wayland、libxkbcommon、pixman、libdrm、freetype2、meson
# LVGL 9.3 源码已内置于 third_party/lvgl，构建时使用仓库内副本
meson setup build --buildtype=debug
ninja -C build

# 在现有 Wayland 会话中创建嵌套窗口，预览界面
./build/keynux-wm -W -c /dev/null

# 无显示设备时用无头后端做联调
./build/keynux-wm -H -d -c /dev/null &
WAYLAND_DISPLAY=wayland-0 foot &
./build/keynuxctl state
./build/keynuxctl screenshot /tmp/keynux.ppm   # 导出当前画面
```

`keynuxctl` 提供 `state`、`tab.next`、`tab.close`、`launcher.toggle`、`launcher.games`、`launcher.apps`、`settings.open`、`settings.close`、`apps.open`、`apps.close`、`apps.reload`、`apps.install`、`apps.remove`、`apps.state`、`services.open`、`services.close`、`services.reload`、`services.state`、`services.start`、`services.stop`、`services.enable`、`services.disable`、`power.open`、`power.close`、`power.suspend`、`power.reboot`、`power.off`、`kb.toggle`、`zoom.toggle`、`layout.set`、`view.launch`、`session.quit` 等命令，详见 `docs/03-window-model.md`、`docs/14-power.md`、`docs/15-package-and-apps.md` 与 `docs/18-network-services.md`。

产品入口：

```sh
./data/cli/keynux status        # 版本、机型、平台、网络、电量、存储、服务与桌面状态
./data/cli/keynux doctor        # 平台、启动、更新与运行条件检查
./data/cli/keynux apps list     # 应用清单
./data/cli/keynux open settings # 打开设置中心
```

## 测试

```sh
# 编译无警告
meson setup build --buildtype=debug -Dwerror=true && ninja -C build

# 无头冒烟：74 项断言覆盖窗口、标签、机型、启动器、设置中心、应用管理、网络服务、电源、输入法、屏幕键盘、实体键盘快捷键、缩放、截屏与退出
WVKBD=/path/to/wvkbd-mobintl WTYPE=/path/to/wtype tests/smoke.sh

# 应用画像：清单覆盖、画像语法、启动包装、专用配置
sh tests/app-profiles.sh

# 产品入口：总览字段、诊断分支、子命令转发与退出码
sh tests/cli.sh

# 内存交换：zram、交换文件、服务依赖与打包声明
sh tests/swap.sh

# 系统包拆分：组件包、元包依赖、构建顺序与更新清单
sh tests/packages.sh

# 网络与蓝牙：登记表、状态读取、启停、开机自启与编号校验
sh tests/services.sh

# 异地组网：Tailscale 登录与 EasyTier 配置、地址、断开与开机自启
sh tests/tailnet.sh
sh tests/easytier.sh

# 软件包服务回归：清单、安装、卸载、权限拒绝、并发与断连
sh tests/package-manager.sh

# 机型描述、更新清单与镜像装配测试
sh tests/device-profiles.sh
sh tests/boot.sh
sh tests/update-check.sh
sh tests/update-apply.sh
sh tests/image-build.sh
```

真机测试按 `docs/07-testing.md` 的分层顺序推进：引导与系统、输入设备、指针与和弦、窗口与标签、屏幕键盘、XWayland 与缩放、内屏，再到应用矩阵与长跑功耗。

## 默认按键

| 组合 | 动作 |
| --- | --- |
| 左摇杆 | 移动虚拟指针 |
| R1 / R2 | 鼠标左键 / 右键（指针模式下） |
| Select + Start | 屏幕键盘开关 |
| L1 + ←/→（或 ↑/↓） | 上一个 / 下一个标签 |
| L1 + A | 关闭当前窗口 |
| L1 + Y | 应用启动器 |
| L1 + X | 缩放模式循环（native → fit → stretch） |
| L1 + B | 标签模式 / 独占模式切换 |
| L1 + Start | 屏幕键盘开关 |
| L1 + Menu | 结束会话 |
| 电源键 | 桌面打开电源菜单；游戏模式直接休眠 |
| 合盖（SP） | 延时休眠，开盖取消未执行的延时 |
| 单选 Select | 2.5 秒指针模式（无摇杆机型用十字键移动、A 点击） |
| R3 | 指针模式锁定开关 |
| 实体键盘方向键 | 启动器焦点移动 |
| 实体键盘 Enter / Space | 启动器启动；首页无窗口时打开启动器 |
| 实体键盘 Esc | 关闭启动器 |
| 实体键盘 Page Up / Page Down | 启动器上一页 / 下一页 |
| 实体键盘 Y / F1 | 首页无窗口时打开启动器；启动器打开时关闭 |
| Alt + Tab / Alt + Shift + Tab | 下一个 / 上一个标签 |
| Super + Space | 打开或关闭启动器；设置等覆盖层打开时先关闭覆盖层 |
| Super + Enter | 打开终端 |
| Super + Q / Alt + F4 | 关闭当前窗口 |
| 实体鼠标 | 移动光标、左键点击、滚轮滚动界面焦点；窗口标题条拖动、右下角缩放 |
| X（首页无窗口） | 打开游戏库 |
| 启动器“设置” | 打开设置中心；方向键选行，←/→ 调整，A 切换，B 返回启动器 |
| 设置第 8 行“应用管理” | 打开应用管理；A 安装/卸载，START 更新已安装的增强功能，X 刷新，Y 切换已安装/全部，L1/R1 翻页，B 返回设置 |
| 设置第 9 行“网络与蓝牙” | 打开网络与蓝牙服务页；A 启动/停止，Y 开机自启，X 刷新，L1/R1 翻页，B 返回设置；蓝牙未安装时显示包名 |

完整键码与状态机见 `docs/02-input-and-keys.md`。实体 X/Y 的丝印顺序与内核上报相反，配置项 `swap_xy=true` 已按丝印校正。屏幕键盘以 layer-shell 图层覆盖在应用之上，键盘区域出现时顶栏与启动器入口保持可用。

## 文档

| 文档 | 内容 |
| --- | --- |
| `docs/01-architecture.md` | 分层、进程模型、模块职责、资源预算 |
| `docs/02-input-and-keys.md` | 设备树键码、指针曲线、和弦状态机、屏幕键盘、中文输入 |
| `docs/03-window-model.md` | 显示层级、标签状态机、强制缩放、IPC 协议 |
| `docs/04-build-and-flash.md` | 构建链、分区布局、引导链、内核与面板、烧录、调试 |
| `docs/05-compatibility.md` | XWayland、缩放环境矩阵、Wine、音频、输入法 |
| `docs/06-roadmap.md` | v0.2–v0.4 计划与风险清单 |
| `docs/07-testing.md` | 静态检查、无头冒烟、真机 bring-up、应用矩阵、稳定性与功耗 |
| `docs/08-kernel.md` | 内核包、设备树、面板与 initramfs |
| `docs/09-game-mode.md` | 全屏直通、输入让行、桌面组合键与操作指引 |
| `docs/10-code-organization.md` | 目录、模块依赖、命名约定与构建入口 |
| `docs/11-game-library.md` | ROM 扫描、核心映射、RetroArch 启动与游戏库验收 |
| `docs/12-multi-device.md` | 机型描述字段、识别顺序、构建与新增机型 |
| `docs/13-system-update.md` | 离线签名包、校验、安装、备份与回退 |
| `docs/14-power.md` | 电池与充电状态、顶栏电量、电源键、合盖休眠、低电量策略与 IPC |
| `docs/15-package-and-apps.md` | 软件包服务、应用清单、命令行、图形应用管理、权限边界与验收 |
| `docs/16-app-adaptation.md` | 应用启动链、画像、mpv/htop 专用配置、小屏与输入边界 |
| `docs/17-swap.md` | zram 与磁盘交换的默认值、服务链路、配置与验收 |
| `docs/18-network-services.md` | 网络服务登记表、SSH 默认策略、权限边界、命令行与图形界面 |
| `docs/19-cli.md` | 产品命令行入口、总览字段、诊断规则、路径覆盖与打包 |
| `docs/20-streaming.md` | Moonlight 串流、Sunshine 配对、参数、输入与故障排查 |
| `docs/21-netmesh.md` | Tailscale 与 EasyTier 异地组网、配置、Moonlight 地址与安全边界 |
| `docs/22-logging.md` | 会话日志、合成器日志、崩溃回栈、渲染看门狗与 journal 持久化 |

## 已知边界

- 内屏需要带 DE33/TCON/面板节点的内核；早期 H700 批次已在实机直接点亮，其他面板变体和上游合入仍待完成。主线内核当前可通过 HDMI 输出工作。
- U-Boot 引导链由 `packages/u-boot-keynux` 构建，按 LPDDR3/LPDDR4 选择变体；镜像脚本保留原引导区内容。
- 屏幕键盘依赖 `wvkbd`，首次启动前需确认该包可用。
- 系统更新依赖可写根、pacman 缓存中的旧包与已部署的更新公钥；p1 启动分区在运行时挂载到 `/boot`，由 `keynux-boot` 事务化更新。当前采用单根分区，A/B 分区列入后续规划。
- 启动分区挂载与开机恢复服务随镜像发布；旧镜像需要重新构建，或手动写入 `/etc/fstab` 并启用 `keynux-boot-recover.service`。
- 应用管理从 Arch 软件仓库安装应用与增强功能；Keynux 与平台核心包的升级不走应用管理，只走 `keynux-update` 的离线签名包。首次安装需要可用网络与已同步的 pacman 数据库。
- 网络与蓝牙服务页只管理登记表内的单元；Samba、VNC、DLNA 与蓝牙需要先在应用管理安装对应集成包，未安装时界面显示状态与包名。SSH 默认关闭，启用后使用系统账户密码，默认密码应立即修改。
- 机型描述中的面板与设备树由内核包提供；profile 仅覆盖参数，设备树文件随内核包安装。
