# 代码组织

Keynux 采用按领域分层的单进程结构。仓库根即 Meson 项目根，源码、公共头文件、运行时数据与打包脚本各自独立。

## 目录

```
src/
  main.c              命令行入口
  meson.build         源码聚合：按领域收集源文件
  core/               进程生命周期、焦点、输出、配置、机型、电源、截图
  input/              Wayland seat、手柄 evdev 后端、按键语义与输入法桥接
  game/               ROM 扫描、扩展名到 libretro 核心的映射、启动命令
  shell/              XDG/XWayland、XDG 弹层、窗口角色、layer-shell、窗口、布局、缩放、游戏模式
  ui/                 LVGL 界面、公共界面设施、主题、桌面项扫描、游戏库、设置中心、应用管理、网络与蓝牙服务、客户端适配与电源菜单
  pkg/                root 软件包服务、协议、清单工具与 keynux-pkg 客户端
  ipc/                控制套接字、请求解析、状态序列化、命令分发与 keynuxctl
  util/               跨模块文本缓冲区与 JSON 字符串转义
include/keynux/       按领域拆分的公共接口
data/session/         会话脚本、应用画像、应用专用配置、systemd 单元
data/cli/             产品命令行入口、状态汇总、运行诊断与桌面项
data/swap/            zram 与磁盘交换脚本、配置、sysctl 与 systemd 单元
data/apps/            应用清单（.app）
data/pkg/             软件包服务 systemd 单元
data/network/         蓝牙与 iwd 配置、Tailscale 与 EasyTier 命令、服务登记表与 keynux-service
data/services/        Samba、VNC、DLNA 的服务配置与 systemd 单元
data/power/           logind 电源键策略与 polkit 规则
data/platforms/       平台描述：架构、根文件系统、内核包、分区几何、卷标与引导偏移
data/devices/         机型描述：平台引用、DTB、面板、摇杆、分辨率与指针参数
data/update/          离线更新命令与 manifest 示例
data/boot/            启动分区事务、平台与机型字段解析库、开机恢复单元
third_party/          LVGL 源码与 lv_conf.h
packages/             Arch 包定义
image/                镜像构建：机型发现、启动分区装配、镜像生成
tests/                无头与设备侧检查
docs/                 设计与验收文档
```

## 模块边界

```mermaid
flowchart TD
    APP[core/app<br/>装配与生命周期] --> SEAT[input/seat<br/>Wayland seat]
    APP --> XDG[shell/xdg<br/>XDG 与 XWayland]
    APP --> LAYER[shell/layer<br/>layer-shell]
    APP --> OUT[core/output<br/>输出与帧]
    APP --> POWER[core/power<br/>电池、电源键、休眠]
    APP --> DEVICE[core/device<br/>机型识别与默认值]
    APP --> IPC[ipc/ipc<br/>控制接口]
    APP --> UI[ui/ui<br/>LVGL]
    APP --> LIB[game/library<br/>ROM 与核心]

    SEAT --> FOCUS[core/focus<br/>焦点与命中]
    SEAT --> PAD[input/pad<br/>设备与事件]
    SEAT --> IME[input/text_input<br/>输入法与候选窗]
    PAD --> INPUT[input/input<br/>和弦与指针]
    XDG --> VIEW[shell/view<br/>窗口对象]
    XDG --> POPUP[shell/popup<br/>XDG 弹层场景树]
    XDG --> ROLE[shell/role<br/>输入法窗口判定]
    VIEW --> ROLE
    LAYER --> UI
    VIEW --> LAYOUT[shell/layout<br/>标签布局]
    VIEW --> SCALE[shell/scale<br/>离屏缩放]
    LAYOUT --> FOCUS
    IME --> FOCUS
    IME --> VIEW
    INPUT --> FOCUS
    INPUT --> GAME[shell/game<br/>游戏直通]
    GAME --> VIEW
    IPC[ipc/ipc<br/>传输与客户端] --> IPCREQ[ipc/request<br/>字段读取]
    IPC --> IPCSTATE[ipc/state<br/>状态序列化]
    IPC --> IPCCMD[ipc/commands<br/>命令分发]
    IPCSTATE --> UI
    IPCCMD --> APPMGR[ui/ui_appmgr<br/>应用管理界面]
    IPCCMD --> SVCMGR[ui/ui_services<br/>网络与蓝牙服务界面]
    IPC --> LAYOUT
    IPC --> GAME
    IPC --> VIEW
    IPC --> SNAPSHOT[core/snapshot<br/>截图]
    UI --> KIT[ui/ui_kit<br/>配色、标签、哈希]
    IPCSTATE --> BUF[util/buf<br/>文本缓冲区]
    IPCCMD --> BUF
    IPCREQ --> BUF
    APPMGR --> APPMGRCLI[ui/appmgr_client<br/>清单、状态与动作]
    SVCMGR --> SVMCLI[ui/services_client<br/>登记表、状态与动作]
    APPMGRCLI --> PKGCLI[keynux-pkg<br/>命令行客户端]
    SVMCLI --> SERVICECLI[keynux-service<br/>命令行客户端]
    SERVICECLI --> SYSTEMD[systemd<br/>登记表内单元]
    PKGCLI --> PKGD[keynux-pkgd<br/>root 软件包服务]
    PKGD --> PACMAN[pacman<br/>事务与仓库]
    UPDATE[keynux-update<br/>离线签名更新] --> BOOT[keynux-boot<br/>启动分区事务]
    BOOT --> BOOTFS["/boot<br/>p1 vfat"]
    BOOT --> BOOTLIB["device-profile.sh<br/>平台与机型字段解析"]
    BOOT --> PLATFORM["/usr/share/keynux/platforms<br/>当前平台描述"]
    BOOT --> MODULES["/usr/lib/modules<br/>内核模块快照"]
    BOOTRECOVER[keynux-boot-recover<br/>开机恢复] --> BOOT
    CLI[keynux<br/>产品命令行入口] --> STATUS[status / about / doctor]
    CLI --> APPS[apps]
    CLI --> SERVICES[services]
    CLI --> NET[network]
    CLI --> BT[bluetooth]
    CLI --> UPDATE
    CLI --> BOOT
    CLI --> CTL[keynuxctl]
    CLI --> GUIDE[keynux-guide]
    STATUS --> PLATFORM
    STATUS --> BOOTFS
    STATUS --> SYSFS["/sys 与 /proc<br/>电池、网络、桌面状态"]
    UI --> OUT
    UI --> LIB
```

`include/keynux/core.h` 保存跨模块共享的 `struct kx_server`、配置与枚举；模块函数声明位于同名头文件。源文件显式包含所用接口，依赖关系保持直接。

`src/core/app.c` 是唯一装配点，按 `seat → xdg → layer` 的顺序注册监听器；后端信号统一由装配点连接。

启动链路位于 `data/boot/`，不参与 Meson 构建。`device-profile.sh` 是镜像脚本与运行时共用的字段解析库，先读机型描述，再按 `platform` 到平台目录解析厂商目录等平台字段；`keynux-boot` 只处理 `/boot` 与模块快照，不读取更新清单，也不调用 pacman。`keynux-update` 在安装前后调用它，包安装、签名校验和版本状态仍由更新器负责。这样启动布局的知识集中在一处，镜像装配和 OTA 使用同一套校验。

产品入口位于 `data/cli/`，同样以 shell 脚本交付。`keynux` 只负责解析子命令与调用底层工具；`lib/common.sh` 保存路径约定与系统事实读取，`lib/status.sh` 负责总览与机器可读输出，`lib/doctor.sh` 负责只读诊断。入口不直接执行 pacman、systemctl 或启动事务，权限边界与底层工具保持一致。

## 构建分层

`meson.build` 只保留项目选项、依赖与可执行文件声明。源码清单由 `src/meson.build` 聚合，每个领域目录自带 `meson.build` 并导出自己的源文件列表：

- `src/core`、`src/shell`、`src/input`、`src/game`、`src/ui`、`src/ipc` 分别维护领域源文件。
- `src/util` 提供跨领域的基础设施，先于其他领域加入聚合列表。
- `src/pkg` 维护 `keynux-pkgd` 与 `keynux-pkg` 的独立源文件集合，包服务与合成器不共享构建目标。
- `keynuxctl` 只引用 IPC 客户端源文件，不链接界面、输入或合成器实现。

领域之间的调用通过 `include/keynux` 的公共接口完成；构建文件只表达文件归属，不复制依赖关系。

## 公共设施

`src/util/buf.c` 统一可变文本缓冲区，提供追加、格式化、JSON 字符串转义与所有权转移。IPC 请求构造、状态序列化与包服务负载共用这一实现。

`src/ui/ui_kit.c` 统一界面配色、标签创建、FNV 哈希、屏幕切换、单调时钟与首字素提取。界面页面只描述布局与交互，不再各自复制这些基础函数。

IPC 按职责拆分为四个编译单元：`ipc.c` 管理套接字与客户端生命周期，`request.c` 读取请求字段，`state.c` 生成会话状态，`commands.c` 分发命令。`kx_ipc_dispatch()` 保留为公共入口，内部转交 `commands.c`。

## 命名约定

- 公共函数以 `kx_<模块>_` 开头，例如 `kx_layout_relayout()`、`kx_seat_init()`。
- 源文件内部的辅助函数使用 `static`，不加模块前缀。
- 结构与枚举使用 `kx_` 前缀，Wayland/wlroots 类型保持原名前向声明。
- 文件按职责命名，例如 `core/output.c`、`shell/layout.c`。

## 构建

```sh
meson setup build --buildtype=debug
ninja -C build
```

交叉编译沿用 `--cross-file`，同时通过 `PKG_CONFIG_SYSROOT_DIR` 与 `PKG_CONFIG_LIBDIR` 指向目标 sysroot。`packages/keynux-wm/PKGBUILD` 直接以仓库根为 Meson 源目录。

## 约束

- 目录、头文件路径与函数签名以当前版本为唯一来源。
- 新增领域目录时同时新增该目录的 `meson.build`，并在 `src/meson.build` 中登记源文件集合。
- 新增模块时先定义头文件与依赖方向，再实现源文件。
- 修改 `src/core/app.c` 的装配顺序时，必须同步更新本文件的模块图与 `docs/01-architecture.md` 的职责表。
