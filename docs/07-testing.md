# 测试

测试按成本与真实度分层：底层检查成本较低，顶层检查贴近真机。合成器与输入逻辑可在无显示设备的环境验证，硬件相关问题在真机上定位。

```mermaid
flowchart TB
    L5["L5 稳定性与功耗<br/>8 小时长跑、内存与温度"] --> L4["L4 应用矩阵<br/>浏览器、播放器、模拟器、Wine"]
    L4 --> L3["L3 真机 bring-up<br/>引导、DRM、按键、内屏"]
    L3 --> L2["L2 打包与镜像<br/>aarch64 构建、分区、extlinux"]
    L2 --> L1["L1 无头冒烟<br/>窗口、标签、启动器、键盘、退出"]
    L1 --> L0["L0 静态检查<br/>编译无警告、脚本语法"]
```

## L0 静态检查

```sh
meson setup build --buildtype=debug -Dwerror=true
ninja -C build

sh -n data/session/keynux-session data/session/keynux-launch \
      data/swap/keynux-swap data/swap/swap.conf \
      data/update/keynux-update data/boot/keynux-boot data/network/keynux-tailnet data/network/keynux-easytier \
      data/boot/device-profile.sh tests/smoke.sh tests/device-profiles.sh \
      tests/boot.sh tests/update-check.sh tests/update-apply.sh \
      tests/package-manager.sh tests/app-profiles.sh tests/swap.sh \
      tests/services.sh tests/tailnet.sh tests/easytier.sh \
      tests/packages.sh tests/image-build.sh tests/code-layout.sh \
      image/device-profile.sh image/boot-files.sh
bash -n image/build-image.sh
shellcheck data/session/keynux-session data/session/keynux-launch \
           data/swap/keynux-swap data/update/keynux-update \
           data/boot/keynux-boot data/boot/device-profile.sh image/build-image.sh \
           data/network/keynux-tailnet data/network/keynux-easytier \
           image/device-profile.sh image/boot-files.sh \
           tests/smoke.sh tests/device-profiles.sh tests/boot.sh \
           tests/update-check.sh tests/update-apply.sh \
           tests/package-manager.sh tests/app-profiles.sh tests/swap.sh \
           tests/services.sh tests/tailnet.sh tests/easytier.sh \
           tests/packages.sh tests/image-build.sh tests/code-layout.sh
```

机型描述与更新清单可以独立于合成器验证：

```sh
sh tests/device-profiles.sh   # 平台字段、机型字段、设备树源、面板固件、摇杆标记
sh tests/boot.sh              # 启动分区备份、恢复、提交、回退与 DTB 规范化
sh tests/update-check.sh      # 清单、机型过滤、SHA-256、签名与 dry-run
sh tests/update-apply.sh      # 更新器与启动事务的成功/失败编排
sh tests/package-manager.sh   # 清单、安装、卸载、更新、权限拒绝、并发与断连
sh tests/app-profiles.sh       # 画像覆盖、语法、启动注入与专用配置
sh tests/swap.sh               # zram、交换文件、服务依赖与打包声明
sh tests/packages.sh           # 系统包拆分、元包依赖、构建顺序与更新清单
sh tests/cli.sh                # 产品入口总览、诊断分支、子命令转发与退出码
sh tests/services.sh           # 网络服务登记、状态、启停与编号校验
sh tests/tailnet.sh             # Tailscale 登录、服务、地址与断开
sh tests/easytier.sh            # EasyTier 配置、服务、地址与断开
sh tests/image-build.sh        # DTB 收集、启动分区布局、引导副本与 FDTDIR
sh tests/code-layout.sh        # 领域构建文件、IPC 边界、界面公共设施与源码登记
```

`tests/app-profiles.sh` 验证 32 项：画像语法正确，`keynux-launch` 按命令名加载画像并拒绝越界名称，版本化命令回退到主画像，Firefox、Chromium、VLC 的关键环境变量已导出，mpv 与 htop 使用系统配置路径，PortMaster 与 OldBits Hub 使用 Wayland SDL 后端。

`tests/swap.sh` 验证 17 项：交换脚本与配置语法、zram 比例与上限、交换文件大小、zram 与交换文件优先级、服务依赖、`swappiness`、包安装声明、安装脚本启用服务与依赖。

`tests/device-profiles.sh` 验证 51 项：平台 id 与文件名一致、平台字段完整、分区与引导偏移为整数、卷标符合 FAT 限制、内核与面板源码目录存在；机型 id 唯一、必填字段完整、不包含平台字段、`platform` 可解析、厂商目录从平台继承、DTS 与面板固件存在、别名均为 DTB，以及四个机型的摇杆标记。

`tests/packages.sh` 验证 119 项：拆分包的定义与旧包替换约束、`keynux-boot` 包内容与 `keynux-devices` 依赖、`keynux-cli` 的入口与桌面项安装、`keynux-network` 的 Tailscale 与 EasyTier 命令、可选依赖、服务单元与桌面项、蓝牙包的 BlueZ 依赖与配置安装、Samba、VNC 与 DLNA 集成包的配置与单元安装、增强功能分类与显式顺序、PortMaster、OldBits Hub 与 RetroArch 的游戏分类与本地仓库打包、核心信息替代与打包期清理、`keynux-devices` 安装平台与机型描述、`keynux-system` 元包依赖与组成清单、各包安装内容、镜像构建顺序与可选功能清理、更新清单与状态查询。

`tests/package-manager.sh` 验证 26 项：清单分类、`order` 排序与附加依赖输出、安装与卸载、安装与更新前刷新索引、单次 16 个包、全部更新与按包名更新、核心包与未安装包的更新拒绝、非法包名与仓库缺失、并发保护、搜索、刷新与断连。

`tests/cli.sh` 验证 60 项：版本与 `status --plain` 字段、总览文本、关于信息、诊断的通过与失败分支、缺少公钥时的警告与退出码、空间不足与低电量判定、各子命令转发与选项保留、`tailnet` 默认状态与登录转发、`easytier` 默认状态与配置转发、帮助、未知命令与桌面项。

`tests/services.sh` 验证 18 项：登记表解析、七项服务状态、启停、开机自启、未安装服务与非法编号。

`tests/tailnet.sh` 验证 10 项：未运行提示、`up` 启动服务并传递认证密钥、登录地址查询、`ip`、`down` 保留登录状态、`enable` 自启、无密钥二维码授权与未知命令。

`tests/easytier.sh` 验证 14 项：未配置提示、配置写入与权限、EasyTier 配置校验、服务重启、等待地址、地址查询、停止、开机自启、非法节点地址与未知命令。

`tests/image-build.sh` 验证 44 项：全部机型 id 唯一、DTB 去重收集、平铺与厂商目录安装、别名内容与普通文件属性、平台 console 与卷标写入、启动分区严格校验、`/boot` 的 PARTUUID 挂载配置、缺少设备树时终止装配、跨平台 profile 的 `rockchip` 目录与别名装配、`FDTDIR /dtbs` 配置，以及构建脚本读取 `PLATFORM`、按平台装配设备树、输出 `keynux-<platform>.img`、不写死分区几何与卷标。

`tests/code-layout.sh` 验证 69 项：源码聚合入口存在、领域目录各自维护 `meson.build`、IPC 传输/解析/状态/分发四个单元齐备且职责标记正确、界面公共设施存在、界面目录不再重复定义配色与标签函数、包服务使用共享缓冲区，以及每个 `.c` 文件都在所属目录的 `meson.build` 中登记。

`tests/boot.sh` 验证 19 项：启动分区严格校验、机型缺少平台时拒绝严格校验、按 `/etc/keynux/platform` 过滤其他平台机型、已安装平台没有机型时拒绝校验、`begin` 备份内核与模块、安装中断后的 `recover`、`commit` 后的扁平 DTB 与别名规范化、`rollback`、缺少规范设备树时拒绝提交，以及核心文件损坏时从回退备份恢复。

`tests/update-apply.sh` 验证 6 项：更新前调用 `begin`、更新后调用 `commit`、成功写入版本状态、提交失败返回非零、失败后调用 `abort` 且不写入当前版本。

通过标准：编译无警告（`-Dwerror=true` 下构建成功），脚本无 shellcheck error 级问题。`SC2086` 一类的 word splitting 提示按实际风险逐条处理。

## L1 无头冒烟

`tests/smoke.sh` 在无显示设备的环境启动合成器（headless 后端 + pixman 渲染），逐项断言并通过 IPC 读取状态：

```sh
WVKBD=/path/to/wvkbd-mobintl WTYPE=/path/to/wtype tests/smoke.sh
```

`wtype` 用于通过 `zwp_virtual_keyboard_v1` 注入实体键盘快捷键，缺失时跳过对应断言；`wvkbd` 缺失时跳过屏幕键盘断言。无头渲染需要可写的 `/dev/shm`，容量不足时会在窗口映射阶段失败。排查时设置 `KEYNUX_SMOKE_KEEP=1` 可以保留临时目录、合成器日志与客户端日志。

覆盖 73 项：

| 分组 | 断言 |
| --- | --- |
| 启动 | IPC 套接字在 5 秒内就绪 |
| 机型 | `KEYNUX_DEVICE=rg35xx-h` 时 `device.id/name/width/stick` 与描述一致 |
| 窗口 | 初始 0 标签；第一个窗口映射并成为活动标签；第二个窗口成为新活动标签 |
| 状态 | `tabBar` 以 JSON 布尔值输出，避免字符串与布尔值混用 |
| 标签 | `tab.next` 循环、`tab.activate` 精确切换 |
| 实体键盘 | `wtype` 注入 Alt+Tab 与 Alt+Shift+Tab 切换标签、Super+Space 开关启动器、Alt+F4 关闭窗口、电源键开关电源菜单（无 wtype 时跳过这 8 项） |
| 启动器 | 打开与关闭后合成器存活、标签数不变、方向键移动焦点 |
| 设置中心 | 打开成功；切换并恢复布局；调整指针死区并写入用户配置；B 返回启动器 |
| 应用管理 | 打开成功；初始焦点落在首项；B 返回启动器；关闭后启动器可见；设置第 8 行进入并返回设置中心 |
| 网络与蓝牙 | 设置第 9 行打开；登记表 7 项；默认焦点 SSH；识别安装状态；刷新；返回设置中心与启动器 |
| 电源 | 伪造 `BAT0` 与 `AC`；读取容量与放电状态；电源菜单开关与焦点；休眠动作记录；刷新后容量、充电与外接电源更新 |
| 输入法 | `text-input-v3` 管理器就绪；输入法初始未接入、未激活；foot 注册文本输入后 `textInputs >= 1`；候选窗初始为 0；关闭窗口后 `textInputs` 归零，新窗口重新注册 |
| 屏幕键盘 | `kb.toggle` 后状态为真，`kb.hide` 后为假（无 wvkbd 时跳过这两项） |
| 缩放 | `zoom.set fit` 返回 `fit` 或按渲染器能力回退到 `native` |
| 截屏 | 文件路径含双引号时请求仍为合法 JSON 并写入截图 |
| 关闭 | 逐个关闭至 0 标签 |
| 启动 | `view.launch` 启动 foot 后标签数为 1 |
| 退出 | `session.quit` 后进程在 3 秒内退出 |
| 健壮性 | 日志无断言失败与段错误 |

需要留证时，可由合成器导出画面：

```sh
keynuxctl screenshot /tmp/keynux.ppm   # 640x480，PPM 无损
```

截图走离屏渲染与共享内存路径，pixman 与 DRM 的 shm 缓冲均可使用；dmabuf 输出返回失败，属于当前实现的边界。

电源分组不依赖真实电池：脚本在 `XDG_RUNTIME_DIR` 下生成 `power_supply/BAT0` 与 `power_supply/AC`，用 `KEYNUX_POWER_SYSFS` 指向该目录，并设置 `KEYNUX_POWER_DRY_RUN=1`，使 `loginctl` 动作只记录到 `lastAction`。刷新测试改写 `capacity`、`status` 与 `online`，再执行 `power.refresh` 断言顶栏与状态同步。

扩展方式：新增 IPC 命令时在脚本尾部追加一段 `ctl <命令>` 加 `check`，保持“每条命令至少一个状态断言”的密度。

无头环境的边界：pixman 只验证布局、焦点、生命周期与协议；dmabuf 离屏缩放、GLES2 合成、DRM 提交都必须到 L3 之后验证。脚本会把缩放回退视为通过，正是为了区分“逻辑正确”与“渲染能力”。

可选的泄漏检查：

```sh
XDG_RUNTIME_DIR=/tmp/kxval valgrind --leak-check=full --error-exitcode=1 \
  ./build/keynux-wm -H -c /dev/null
```

wlroots 与 Mesa 在退出路径上存在已知的一次性分配。判定标准为稳定状态下 RSS 不随操作增长，valgrind 报告仅作参考。

### 游戏库

在镜像的 `game_dirs` 放入测试 ROM，在 `core_dir` 放入对应核心文件，或用可执行桩替代 RetroArch：

```sh
keynuxctl output.focus 1
keynuxctl launcher.games
keynuxctl state   # launcher.games=true，total 与实际 ROM 数一致
keynuxctl ui.key x  # 切到应用列表
keynuxctl ui.key x  # 切回游戏库
keynuxctl ui.key a  # 启动当前游戏
```

启动桩应记录参数，核对 `-f -L <core_dir>/<core> <rom>`；桩退出后确认 `launcher.open=true` 且 `launcher.games=true`。移走核心并执行 `keynuxctl launcher.reload`，副标题应显示“核心未安装”，按 `A` 后启动器保持打开。640×480 与 1280×720 各截一张图，检查卡片、页码与底栏提示。

### 桌面预览（可选）

无掌机时也可预览界面：在任意 Wayland 桌面（含 WSLg、Sway、GNOME）中运行

```sh
WAYLAND_DISPLAY=wayland-0 ./build/keynux-wm -W -c /dev/null
```

合成器作为父会话的客户端显示一个标题为 `Keynux` 的窗口，内部按 640x480 布局。窗口尺寸由父合成器决定（常见 1280x720），布局按实际输出尺寸计算；随后 `WAYLAND_DISPLAY=wayland-0 foot` 即可在里面开窗口、切标签。此路径验证界面与交互；DRM、内屏与按键设备在真机阶段验证。

## L2 打包与镜像

在 aarch64 chroot 中构建，避免仅在 x86_64 上构建造成的误判：

```sh
sudo KEYNUX_SRC=$PWD ./image/build-image.sh
```

默认构建当前平台的全部机型。调试时可用 `DEVICES=rg35xx-h` 只构建一个机型。

检查项：

| 对象 | 命令 | 通过标准 |
| --- | --- | --- |
| 包内容 | `pacman -Qlp keynux-wm` | 二进制、配置、systemd 单元齐全 |
| 单元文件 | `systemd-analyze verify keynux.service keynux-boot-recover.service` | 无 error |
| 分区表 | `sfdisk -d build/keynux-allwinner-h700.img` | 首分区从平台 `boot_offset_mib` 开始，p1 尺寸为 `boot_size_mib` |
| 文件系统 | `fsck.vfat -n`、`e2fsck -fn` | 无错误 |
| 启动挂载 | 镜像内 `/etc/fstab` | 平台启动分区 PARTUUID 挂载到 `/boot`，带 `nofail` 与 30 秒设备超时 |
| 引导配置 | 挂载 p1 查看 `extlinux/extlinux.conf` | `LINUX`、`FDTDIR /dtbs`、`root=PARTUUID` 与平台 console 四项与镜像一致，且没有固定 `FDT` |
| 设备树 | p1 下 `dtbs/` 与 `dtbs/<平台厂商目录>/` | 当前平台四款机型的 `.dtb` 均存在，profile 中的 U-Boot 别名可解析 |
| 启动事务 | `keynux-boot verify --strict`、`keynux-boot status` | 核心文件与当前平台全部机型 DTB 完整，状态目录可读 |
| 平台记录 | 镜像内 `/etc/keynux/platform` | 内容为构建所用平台 id |
| 机型 profile | `pacman -Qlp keynux-devices` 与镜像 `/usr/share/keynux/{platforms,devices}` | 平台与四份机型 profile 全部安装，镜像不写死 `/etc/keynux/device` |
| 更新包 | `keynux-update check`、`apply --dry-run`、`apply`、`rollback` | 校验、安装、启动分区提交、回退均成功，状态文件指向正确目录 |

镜像构建之后先用 `qemu-system-aarch64` 直接引导内核与 initramfs 验证用户态启动，能在上机前排除大部分打包错误。

## L3 真机 bring-up

按顺序验证，每一步失败都能定位到具体层，减少反复烧卡。

### 1. 引导与系统

保留原卡前 8MiB 写入镜像，HDMI 接显示器，串口 115200 观察日志。

| 检查 | 命令 | 通过标准 |
| --- | --- | --- |
| 引导链 | 串口输出 | U-Boot 输出 `Booting` 并跳转内核 |
| 内核启动 | `dmesg` | 无 `Call trace`，根分区挂载成功 |
| 启动分区 | `findmnt /boot`、`keynux-boot verify --strict` | p1 挂载为 vfat，核心文件与机型 DTB 完整 |
| 服务 | `systemctl status keynux-boot-recover keynux` | 恢复服务成功退出，合成器随后启动 |
| 显示 | `ls /sys/class/drm` | 出现 `card0-HDMI-A-1` 等连接器 |

### 2. 输入设备

```sh
evtest                      # 选择 gpio-keys-gamepad
evtest /dev/input/eventN    # adc-joystick，拨动摇杆看 ABS_X/ABS_Y
libinput debug-events       # 确认音量键与合盖开关被 libinput 接管
keynuxctl state             # power 字段应给出电池、容量、充放电与外接电源
sudo evtest                 # 选择电源键，确认 KEY_POWER 上报
```

电源与合盖按以下顺序验证：

| 检查 | 方法 | 通过标准 |
| --- | --- | --- |
| 电源键 | 桌面短按 | 打开电源菜单，方向键移动焦点，B 关闭 |
| 二次确认 | 选中重启或关机后按 A，再按 A | 第一次进入确认态，第二次提交 `loginctl` |
| 游戏模式 | 进入游戏后按电源键 | 直接休眠，不显示菜单 |
| 合盖 | 合盖后等待 `lid_suspend_delay_ms` | 系统进入 suspend；开盖恢复原标签 |
| 忽略合盖 | `lid_action=ignore` 后合盖 | 只更新 `lidClosed`，不挂起 |
| 低电量 | 放电至阈值附近 | 顶栏变红并提示；接入电源后提示与关机计时取消 |

逐键核对 `docs/02-input-and-keys.md` 的键码表：A=`BTN_EAST`、B=`BTN_SOUTH`、X=`BTN_NORTH`、Y=`BTN_WEST`，L1=`BTN_TL`、R1=`BTN_TR`，L2/R2=`BTN_TL2`/`BTN_TR2`，Select=`BTN_SELECT`、Start=`BTN_START`、Menu=`BTN_MODE`。键码不符时优先核对设备树，代码保持原状。

摇杆检查两项：

1. 方向：向右推 `ABS_X` 值应朝设备树 `abs-range` 的对应端变化；方向相反说明区间未按 `EVIOCGABS` 归一化。
2. 采样：`evtest` 连续拨动时事件间隔应接近设备树 `poll-interval`，默认 60ms 体现为明显阶梯，可作为改 `20ms` 的依据。

### 3. 指针与和弦

| 检查 | 方法 | 通过标准 |
| --- | --- | --- |
| 死区 | 松手静置 5 秒 | 光标不漂移 |
| 速度 | 满杆横越 640px | 0.6–0.9 秒 |
| 精细度 | 半杆轻推 | 单次移动 1–3px |
| 点击 | R1/R2 | 指针模式下按下与释放对应左右键 |
| 指针模式判定 | 打开终端与全屏游戏各一次 | 终端有指针，游戏无指针 |
| 和弦 | L1+方向、L1+A、L1+Y、L1+X、L1+Start、L1+Menu | 每个组合触发对应动作，顶栏提示正确 |
| 游戏组合 | L1+R1 进入、L1+R1+Menu 退出 | 进入后组合键由应用接收，退出后桌面组合恢复 |
| 无摇杆降级 | Plus/SP 机型单选 Select | 2.5 秒指针窗口内十字键移动、A 点击 |

### 4. 游戏直通

启动 `foot -F` 或用 `keynuxctl game.enter` 让当前窗口进入游戏模式：

| 检查 | 方法 | 通过标准 |
| --- | --- | --- |
| 状态 | `keynuxctl state` | `game.active`、`tabs[].fullscreen`、`outputs[].game` 同时为 true |
| 桌面层 | 观察 640×480 与 1280×720 | 顶栏、标签栏、边框全部消失 |
| 几何 | 截图取像素 | 窗口内容从输出 `(0,0)` 覆盖整屏 |
| 输入 | 游戏中按 L1、Select 组合 | 应用收到按键，桌面保持静默 |
| 退出 | L1+R1+Menu、`keynuxctl game.exit`、应用取消全屏 | 三条路径都能回到桌面并恢复原几何 |
| 双输出 | 内屏进游戏、外接屏留桌面 | 只有游戏所在输出隐藏桌面层 |
| 操作指引 | 启动器“操作指引”或 `keynux-guide` | 终端显示完整指引，`less`/`more` 可翻页 |
| 直通扫描 | 真机 DRM 日志或画面撕裂/延迟对比 | 单层不透明全屏时由 DRM 直接扫描；弹出菜单后恢复合成 |

QEMU 的 headless 后端没有 DRM 扫描平面，直通扫描只能在 H700 真机确认；其余项目已在 QEMU 用 640×480 与 1280×720 双输出验证。组合键通过虚拟手柄注入验证：`L1+R1` 进入游戏模式，`L1+R1+Menu` 退出并恢复桌面。

### 5. 窗口与标签

打开终端、浏览器、RetroArch 各一个：

| 检查 | 通过标准 |
| --- | --- |
| 新窗口入栈 | 新窗口占满工作区，顶栏标签序号递增 |
| 切换时延 | L1+方向后新标签在一帧内可见，操作流畅 |
| 焦点正确 | 切换后按键进入新窗口，输入法跟随 |
| 关闭回落 | L1+A 后焦点回退到右侧标签，右侧为空时回退到最左侧 |
| 独占模式 | `L1+B` 切 kiosk 后开新窗口，旧窗口被关闭 |
| 顶栏不遮挡 | 顶栏固定占用顶部 28px，正文首行完整显示 |

### 6. 屏幕键盘

| 检查 | 通过标准 |
| --- | --- |
| 呼出 | Select+Start 后 wvkbd 从底部弹出，高度约 220px |
| 输入 | 在 `cat` 中按键，字符正确回显 |
| 组合键 | 键盘上的 Shift、Ctrl 与符号层可用 |
| 焦点 | 键盘弹出后按键事件进入屏幕键盘 |
| 收起 | 再按一次组合键，键盘消失，焦点回到应用 |
| 顶栏可见 | 键盘弹出时顶栏仍完整显示，启动器入口可用 |

### 7. 界面与排版

| 检查 | 通过标准 |
| --- | --- |
| 中文渲染 | 首页、顶栏、启动器中的中文完整显示，无空白格与方框 |
| 文本基线 | 放大截取含中英文混排的标签与卡片，字符落在同一基线，无逐字上下漂移 |
| 文本截断 | 长中文标签截断在完整字符边界，末尾为省略号 |
| 首页 | 无窗口时显示 Keynux 标识、中文说明、按键提示卡与当前输出尺寸 |
| 顶栏常驻 | 无窗口、单窗口、启动器打开三种状态下顶栏都可见，高度 28px |
| 启动器 | 3x3 网格、选中描边、A 启动、B 返回、L1/R1 翻页与鼠标点击均可用 |
| 720p 排版 | 1280x720 输出使用 18/24/36/60px 字号，首页与启动器布局完整 |
| 实体键位 | 按上方的 X 触发缩放，按左侧的 Y 打开启动器 |

### 8. XWayland 与缩放

```sh
DISPLAY=:0 xeyes          # 旧 X11 程序窗口进入标签管理
DISPLAY=:0 xterm -geometry 160x60   # 超尺寸窗口，用于验证缩放
```

| 检查 | 通过标准 |
| --- | --- |
| 惰性启动 | X11 客户端出现前 `pgrep Xwayland` 为空，连接后进程出现 |
| 菜单定位 | X11 程序的右键菜单出现在指针位置，不偏移 |
| fit | 1280x960 客户端等比缩放到 640x480 内，上下保留边距 |
| stretch | 拉伸至全屏，比例失真且内容保持完整 |
| 回退 | 渲染器不支持 ARGB8888 时记录错误并保持 native，程序可用 |

### 9. 内屏（补丁就绪后）

| 检查 | 方法 | 通过标准 |
| --- | --- | --- |
| 模式 | `modetest -c` | 出现 640x480 模式 |
| 彩条 | `modetest -s <connector>@<crtc>:640x480` | 无花屏、无色偏 |
| 灰阶 | 显示 16 级灰阶图 | 无明显断层与色带 |
| 闪烁 | 相机 1/1000 秒拍摄白场 | 无水波纹 |
| 背光 | 调节 `brightness` | 线性变化，无频闪 |
| 撕裂 | 快速滚动终端 | 无水平撕裂 |

## L4 应用矩阵

每项记录：能否启动、是否可操作、内存占用、帧率、异常日志。

| 应用 | 启动方式 | 通过标准 |
| --- | --- | --- |
| foot | 启动器“终端” | 打开、输入、切换正常 |
| Firefox | 启动器或 `keynux-launch firefox` | 页面可读，地址栏可输入，内存不超过 400MB |
| Thunderbird | 启动器或 `keynux-launch thunderbird` | 账户页可读，邮件列表可滚动 |
| Chromium | `keynux-launch chromium` | 页面可读，滚动流畅，地址栏可输入 |
| mpv | `keynux-launch mpv <文件>` | 480p 30fps 保持 30fps，硬解可用时 CPU 低于 40% |
| VLC | 启动器或 `keynux-launch vlc` | 控件不越界，播放与字幕菜单可操作 |
| Kodi | 启动器或 `keynux-launch kodi` | GLES 初始化，主菜单可导航，播放正常 |
| GIMP | 启动器或 `keynux-launch gimp` | 工具箱与画布不被裁切，菜单可打开 |
| LibreOffice | 启动器或 `keynux-launch libreoffice` | 启动中心与文档窗口可读，菜单可打开 |
| htop | 启动器或 `keynux-launch htop` | 640 宽下两列仪表完整，进程列表可滚动 |
| RetroArch | `keynux-launch retroarch` | 菜单可导航，游戏 60fps |
| Wine (FEX/box86) | `KEYNUX_PROFILE=wine keynux-launch wine <程序>` | 能进入窗口，操作可响应 |
| X11 工具 | `DISPLAY=:0 xterm` | 窗口进入标签管理 |

内存判定：`free -m` 中可用内存保持在 80MB 以上；低于该值时换用更轻的替代程序或调整画像。

## L5 稳定性与功耗

| 项目 | 方法 | 通过标准 |
| --- | --- | --- |
| 8 小时长跑 | 脚本循环切标签、开关键盘、开关启动器 | 无崩溃，RSS 增长小于 5MB |
| 文件描述符 | 统计 `/proc/<合成器 pid>/fd` 条目数，长跑前后对比 | 增长不超过 5 |
| 空闲功耗 | `cat /sys/class/power_supply/*/power_now` | 1.5W 以内 |
| 满载功耗 | 播放 480p 视频 + 浏览器 | 4W 以内 |
| 温度 | `cat /sys/class/thermal/thermal_zone*/temp` | 长时间运行低于 75°C |
| 反复重启 | 连续开关机 20 次 | 每次都能进入合成器 |
| 交换压力 | `stress-ng --vm 1 --vm-bytes 900M --timeout 60s` | zram 出现数据，系统不触发 OOM，交换文件按低优先级承担溢出 |

长跑脚本可以直接复用 IPC：

```sh
for i in $(seq 1 500); do
  keynuxctl tab.next >/dev/null
  keynuxctl kb.toggle >/dev/null
  keynuxctl launcher.toggle >/dev/null
  keynuxctl launcher.toggle >/dev/null
done
```

## 缺陷记录

每条缺陷包含六项，便于在无设备的机器上复现：

1. 复现步骤（按键序列或 `keynuxctl` 命令）。
2. 期望结果与实际结果。
3. `keynuxctl state` 快照。
4. 合成器日志片段（`keynux-wm -d` 输出）。
5. 环境：机型、DTB 名、内核版本（`uname -r`）、渲染器（`WLR_RENDERER`）。
6. 首次出现该问题的提交。

阻断发布的问题包括：合成器崩溃、输入失效、会话无法退出、内存持续增长、内屏显示失败。
