# 架构

## 目标与硬约束

| 约束 | 数值 | 设计后果 |
| --- | --- | --- |
| 屏幕 | 内屏 640x480；外接最高 1280x720 | 单窗口覆盖工作区；顶栏常驻 28px；大屏按 1.5 倍字号排版 |
| 内存 | 1GB LPDDR4 | 合成器常驻预算控制在 50MB 以内；LVGL 绘制缓冲按输出尺寸分配；默认 zram 与 512MiB 交换文件 |
| GPU | Mali-G31 MP2（Panfrost） | 场景合成使用 GLES2；桌面 UI 由 LVGL 在 CPU 绘制 |
| 输入 | 十字键、ABXY、L1/R1、L2/R2、Select/Start、Menu；H 机型另有双摇杆；USB/蓝牙键盘鼠标 | 指针与快捷键由按键组合、实体鼠标和实体键盘共同产生 |
| 会话 | USB 与蓝牙键盘鼠标经 libinput 接入 | 屏幕键盘作为按需启动的 layer-shell 客户端 |

## 分层

```mermaid
flowchart TB
    subgraph kernel["内核与系统服务"]
        DRM["DRM/KMS + Panfrost"]
        EVDEV["evdev 手柄与 gpio-keys"]
        SEATD["seatd"]
        SND["PipeWire / WirePlumber"]
    end

    subgraph wm["keynux-wm（单进程）"]
        BE["wlr_backend<br/>DRM + libinput"]
        SCENE["wlr_scene<br/>窗口层 / 覆盖层"]
        LAYOUT["kx_layout<br/>标签与几何"]
        RC["kx_scale<br/>离屏重采样"]
        INPUT["kx_input<br/>evdev + 虚拟指针 + 和弦"]
        IME["kx_text_input<br/>text-input-v3 ↔ input-method-v2"]
        UI["kx_ui<br/>LVGL 顶栏 / 首页 / 启动器"]
        SURF["kx_ui_surface<br/>ARGB8888 → wlr_buffer"]
        IPC["kx_ipc<br/>Unix 套接字"]
    end

    subgraph clients["客户端"]
        WL["Wayland 应用"]
        X11["X11 应用<br/>经 XWayland"]
        OSK["wvkbd<br/>layer-shell"]
        CTL["keynuxctl"]
    end

    EVDEV --> INPUT
    INPUT --> LAYOUT
    INPUT --> UI
    LAYOUT --> SCENE
    RC --> SCENE
    UI --> SURF
    SURF --> SCENE
    SCENE --> BE
    DRM --> BE
    WL --> SCENE
    X11 --> SCENE
    OSK --> SCENE
    CTL --> IPC
    IPC --> LAYOUT
    IPC --> UI
    SEATD --> BE
    SND --> WL
```

## 进程模型

| 进程 | 生命周期 | 职责 |
| --- | --- | --- |
| `keynux-wm` | 会话主进程 | 合成、输入、标签管理、LVGL 桌面 UI、IPC 服务 |
| `keynux` | 一次性 | 产品总览、运行诊断与组件子命令分派 |
| `keynuxctl` | 一次性 | 向合成器发送控制指令，供脚本与调试使用 |
| `wvkbd` | 按需启动 | 屏幕键盘，经 `zwp_virtual_keyboard_v1` 注入按键 |
| `fcitx5` | 随会话启动 | 中文输入法，经 `zwp_input_method_v2` 接收状态并提交文本 |
| 应用进程 | 按需启动 | 由 `keynux-launch` 注入环境后执行 |

`kx_input` 以库的形式链接进合成器，与 seat 事件源保持同一进程。原因有两点：

1. `wlr_seat` 的事件注入由合成器进程内的指针与键盘对象处理；外部进程通过 `wlr_virtual_pointer` 与 `zwp_virtual_keyboard_v1` 注入事件，按键时序精度受进程边界限制。
2. 和弦热键需要在“修饰键按下”时抓取设备；负责读取该 evdev 节点的进程可以安全执行 `EVIOCGRAB`。

需要跨进程控制时走 `kx_ipc`，协议与命令见 `docs/03-window-model.md`。

## 模块职责

| 文件 | 职责 | 关键依赖 |
| --- | --- | --- |
| `src/core/app.c` | 后端、渲染器、场景与模块装配，事件循环生命周期 | wlroots 0.20 |
| `src/core/device.c` | 机型描述解析、设备树识别与默认配置应用 | `device.h`、`config.h` |
| `src/core/focus.c` | 焦点切换、窗口命中测试、进程派生 | `wlr_seat`、`wlr_scene` |
| `src/core/output.c` | 输出接入、场景输出、逐帧提交 | `wlr_scene_output` |
| `src/core/power.c` | 电池与充电状态、电源键、合盖休眠、低电量策略与 logind 动作 | sysfs、`wlr_switch`、logind |
| `src/input/seat.c` | 指针、键盘、输入设备与选区事件 | `wlr_seat`、`wlr_cursor` |
| `src/input/pad.c` | 手柄设备发现、热插拔、事件解码与 `EVIOCGRAB` | evdev、inotify |
| `src/input/input.c` | 指针积分、和弦语义、屏幕键盘 | `wlr_cursor` |
| `src/input/text_input.c` | `text-input-v3` 与 `input-method-v2` 桥接、候选窗场景层、键盘抓取转发 | `wlr_text_input_v3`、`wlr_input_method_v2` |
| `src/shell/xdg.c` | XDG shell、弹层、窗口装饰、XWayland | `wlr_xdg_shell`、`wlr_xwayland` |
| `src/shell/layer.c` | layer-shell 表面与屏幕键盘图层 | `wlr_layer_shell_v1` |
| `src/shell/view.c` | 窗口对象、生命周期、几何下发 | `kx_view` |
| `src/shell/layout.c` | 标签增删、焦点环、独占模式、顶栏高度 | `kx_view` |
| `src/shell/game.c` | 游戏直通进入、退出与状态保存 | `kx_view`、`kx_input` |
| `src/game/library.c` | ROM 扫描、扩展名到核心映射、RetroArch 启动命令 | `kx_game`、`keynux-launch` |
| `src/shell/scale.c` | 离屏渲染与缩放贴图 | `wlr_allocator`、`wlr_render_pass` |
| `src/ui/ui.c` | LVGL 生命周期、display/flush、每输出字体选择 | LVGL、`kx_ui_surface` |
| `src/ui/ui_kit.c` | 统一配色、标签、哈希、屏幕切换与时间读取 | LVGL |
| `src/ui/ui_surface.c` | ARGB8888 CPU 表面提交为 `wlr_buffer` | `wlr_scene_buffer` |
| `src/ui/ui_theme.c` | FreeType 字体加载、640/720 两档字号与回退 | `freetype2` |
| `src/ui/ui_apps.c` | `.desktop` 扫描、字段码清理、画像推断、排序与终端回退 | `dirent.h` |
| `src/ui/ui_bar.c` | 顶栏品牌、窗口标签、状态提示、时钟 | LVGL Flex |
| `src/ui/ui_overlay.c` | 首页、启动器、游戏库、设置页、应用管理、网络与蓝牙服务覆盖层；外部应用经 `keynux-launch` 启动 | LVGL Flex/Label |
| `src/ui/ui_power.c` | 电源菜单、电池摘要、休眠/重启/关机确认 | LVGL Flex、`power.h` |
| `src/ui/ui_settings.c` | 设置中心、行式参数调整、即时应用与用户配置保存 | LVGL Flex、`config`、`layout`、`view` |
| `src/ui/ui_appmgr.c` | 应用清单浏览、安装/卸载确认框、分页与任务轮询 | LVGL Flex |
| `src/ui/appmgr_client.c` | 读取应用清单与软件包状态，校验包名并提交安装、卸载或更新动作 | `pkg.h`、`keynux-pkg` |
| `src/ui/ui_services.c` | 网络与蓝牙服务列表、焦点、分页与状态提示 | LVGL Flex |
| `src/ui/services_client.c` | 读取服务登记表状态，提交启停与开机自启动作 | `keynux-service` |
| `src/pkg/pkgd.c` | root 软件包服务：请求校验、pacman 任务、状态与日志 | Unix socket、`pacman` |
| `src/pkg/ctl.c` | `keynux-pkg` 命令行客户端 | Unix socket、`pkg_protocol.h` |
| `src/pkg/common.c` | 包名校验、清单解析与套接字请求 | `dirent.h`、Unix socket |
| `src/util/buf.c` | 可变文本缓冲区与 JSON 字符串转义 | 无 |
| `src/ipc/ipc.c` | 控制套接字、客户端生命周期与请求边界 | `wl_event_loop` |
| `src/ipc/request.c` | 行式请求的字符串与整数字段读取 | `util/buf.h` |
| `src/ipc/state.c` | 会话状态序列化 | `ui.h`、`power.h`、`view.h` |
| `src/ipc/commands.c` | 命令到合成器与界面接口的分发 | `ui.h`、`layout.h`、`game.h` |
| `src/ipc/ctl.c` | `keynuxctl` 命令行客户端 | Unix socket、`util/buf.h` |

依赖方向保持单向：`include/keynux/core.h` 仅描述共享状态，模块函数声明位于各模块同名头文件。`src/core/app.c` 是唯一装配点，按 `seat → text_input → xdg → layer` 顺序注册监听器；输入模块内部由 `pad` 负责设备、`input` 负责语义。`config` 保持独立；`device` 依赖 `config` 字段与设备树文件；`ui_surface` 依赖 wlroots 缓冲类型；`shell` 依赖窗口与布局接口，UI 通过 `ui.h` 暴露状态查询与按键消费；应用管理、网络与蓝牙服务分别经 `appmgr_client`、`services_client` 调用命令行，界面层不直接拼装命令或解析输出。IPC 以 `ipc.c` 为传输边界，`request.c` 只解析字段，`state.c` 只序列化状态，`commands.c` 只做命令分发。启动配置顺序为 `config_init → device_detect → device_apply → 系统配置 → 用户配置`。

## 一帧的数据流

```mermaid
sequenceDiagram
    participant PAD as 手柄 evdev
    participant IN as kx_input
    participant UI as kx_ui (LVGL)
    participant LAY as kx_layout
    participant SC as wlr_scene
    participant OUT as DRM 输出

    PAD->>IN: BTN_TL 按下（启动抓取）
    PAD->>IN: BTN_DPAD_RIGHT 按下
    IN->>UI: 打开启动器或更新顶栏状态
    IN->>LAY: 焦点切换到下一标签
    LAY->>SC: 启用新视图节点，禁用旧节点
    UI->>SC: 提交顶栏与覆盖层缓冲
    OUT->>SC: frame 事件
    SC->>OUT: 合成并提交
```

LVGL 的 `lv_timer_handler()` 由合成器每 16ms 调用一次；截图前调用 `lv_refr_now()`，保证场景缓冲已经包含最新界面。

## 资源预算

| 项目 | 估算 | 说明 |
| --- | --- | --- |
| 合成器常驻内存 | 30–50 MB | 含 wlroots、GLES2 上下文、字体面与字形缓存 |
| 字体面 | 约 12 MB | Noto Sans CJK 子集，进程内只加载一份 |
| 字形缓存 | 2–6 MB | 按实际出现的汉字增长，上限由 FreeType 缓存控制 |
| LVGL 堆 | 512 KB | 控件、样式、布局与标签对象 |
| 顶栏绘制缓冲 | 640x28x4 ≈ 70 KB | 每个输出一块，尺寸随输出宽度变化 |
| 覆盖层绘制缓冲 | 640x452x4 ≈ 1.16 MB | 每个输出一块，尺寸随输出尺寸变化 |
| 720p 覆盖层缓冲 | 1280x692x4 ≈ 3.54 MB | 仅外接输出存在时分配 |
| 缩放离屏缓冲 | 与客户端表面同尺寸 | 仅当前标签持有，切换后随场景节点释放 |
| 空闲 CPU | 单核 3% 以内 | 16ms UI 定时器与指针事件驱动，空闲时保持现有界面缓冲 |
