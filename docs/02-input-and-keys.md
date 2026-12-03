# 输入模型与键位

## 设备事实（来自主线设备树）

`packages/linux-keynux/sun50i-h700-anbernic-rg35xx-2024-rev6-panel.dts` 与 `sun50i-h700-anbernic-rg35xx-h-rev6-panel.dts` 给出了按键与摇杆的完整描述，Keynux 的键位表直接按它实现。

| 物理键 | 内核键码 | 说明 |
| --- | --- | --- |
| A / B / X / Y | `BTN_EAST` / `BTN_SOUTH` / `BTN_WEST` / `BTN_NORTH` | 实体 X 在上、Y 在左；内核上报与丝印相反，由 `swap_xy` 校正 |
| 十字键 | `BTN_DPAD_UP/DOWN/LEFT/RIGHT` | 独立四键，非 hat 轴 |
| L1 / L2 / R1 / R2 | `BTN_TL` / `BTN_TL2` / `BTN_TR` / `BTN_TR2` | L2/R2 为数字键，无模拟量 |
| Select / Start / Menu | `BTN_SELECT` / `BTN_START` / `BTN_MODE` | Menu 位于机身侧面 |
| 摇杆按下（H） | `BTN_THUMBL` / `BTN_THUMBR` | 与 `adc-joystick` 同一设备 |
| 音量 | `KEY_VOLUMEUP` / `KEY_VOLUMEDOWN` | 独立 `gpio-keys-volume` 设备，带自动重复 |
| 电源 | `KEY_POWER` | AXP717 电源键，按下后由会话处理 |
| 合盖（SP） | `SW_LID` | 输入类型为 `EV_SW` |

摇杆由 `adc-joystick` 提供，四轴经 `io-channel-mux` 分时采样：

| 轴 | 键码 | 设备树区间 | 采样 |
| --- | --- | --- | --- |
| 左摇杆 X / Y | `ABS_X` / `ABS_Y` | `4096..0` / `0..4096` | `poll-interval = 60ms` |
| 右摇杆 X / Y | `ABS_RX` / `ABS_RY` | `0..4096` / `4096..0` | 同上 |

区间存在反向（例如 `4096..0`），Keynux 在打开设备时读取 `EVIOCGABS`，按 `(value - center) / half_range` 归一化，方向自动与物理方向一致。

实体按键丝印与内核码在 RG35XX Plus 上相反：上方的 X 上报 `BTN_WEST`，左侧的 Y 上报 `BTN_NORTH`。`kx_input` 默认读取 `swap_xy=true`，把 `BTN_WEST` 解释为 X、`BTN_NORTH` 解释为 Y，使 `L1 + X` 始终对应缩放、`L1 + Y` 始终对应启动器。若某批主板回读方向正常，将配置改为 `swap_xy=false` 即可。

`60ms` 的采样间隔对指针而言精度较低。指针按 8ms 积分并插值，能够满足基本操作；将设备树的 `poll-interval` 调整为 `20` 后操作连续性明显提升，代价是空闲唤醒从每秒 16 次增加到 50 次。

## 手柄采用独立 evdev 通道的原因

libinput 适合统一管理键盘、触摸与开关设备；设备抓取接口位于 evdev 层，libinput 在“修饰键按下”期间仍会分发同一次按键。因此：

- 手柄与摇杆由 `kx_input` 直接 `open("/dev/input/eventN")`，只读、非阻塞。
- 活动输入法（键盘、音量、合盖）仍由 wlroots 的 libinput 后端处理。
- 普通状态下设备保持可读，模拟器、游戏与 Steam 输入可直接读取同一节点。

```mermaid
stateDiagram-v2
    [*] --> 直通: 打开设备（普通模式）
    直通 --> 抓取: L1 或 Select 按下
    抓取 --> 直通: 修饰键全部释放
    抓取 --> 抓取: 组合键触发（关闭窗口/切换标签/启动器）
    直通 --> 指针窗口: 单选 Select（2.5 秒）
    指针窗口 --> 直通: 超时
    直通 --> 指针锁定: R3
    指针锁定 --> 直通: R3
```

抓取带来的可见现象：按下 L1 的瞬间，该次 `BTN_TL` 事件仍可能被已打开设备节点的应用读到；L1 之后按下的键则由合成器独占。该窗口限制在一帧以内。

## 虚拟指针

```mermaid
flowchart LR
    A["ABS_X / ABS_Y<br/>0..4096"] --> B["归一化到 -1..1<br/>按实际 min/max"]
    B --> C{"模长 < 死区<br/>0.14"}
    C -- 是 --> D["速度归零"]
    C -- 否 --> E["重标定 (m-dz)/(1-dz)"]
    E --> F["指数曲线 pow(x, 1.6)"]
    F --> G["速度 = m × 900 px/s"]
    G --> H["每 8ms 积分一次<br/>wlr_cursor_move"]
    H --> I["命中测试 → seat 指针事件"]
```

参数位于 `/etc/keynux/keynux.conf`：

| 参数 | 默认 | 作用 |
| --- | --- | --- |
| `pointer_deadzone` | 0.14 | 低于该模长视为摇杆回中，抑制抖动 |
| `pointer_curve` | 1.6 | 越大越偏“慢速精细、快速甩动” |
| `pointer_max_speed` | 900 | 满杆时每秒移动的像素数，横穿 640px 约需 0.7 秒 |
| `pointer_tap_hold_ms` | 2500 | 单选 Select 后指针模式保持时长 |

机型 profile 会在系统配置之前写入对应默认值：RG35XX H 使用 0.14 / 1.6 / 900，无摇杆机型使用 0.22 / 1.8 / 760。系统配置与用户配置仍可覆盖这些值。

指针事件仅在“指针模式”下投递，以降低游戏内误点概率：

1. 客户端调用 `set_cursor` 并给出非空光标时，进入指针模式（桌面应用、浏览器、终端都属此类）。
2. 客户端隐藏光标（游戏常见）时退出指针模式，R1/R2 保持无点击。
3. R3 可锁定指针模式，供 Wine 游戏菜单等特殊场景使用。
4. 无摇杆机型（Plus、SP、2024）通过单选 Select 打开 2.5 秒指针窗口，用十字键以 16px/次的步长移动、A 键点击。

游戏模式采用独立的输入路径：鼠标移动与按键直接投递到游戏表面，界面命中、窗口拖动与缩放保持停用；退出游戏模式后恢复指针模式，光标重新可见。

## 组合键

| 组合 | 动作 | 实现位置 |
| --- | --- | --- |
| Select + Start | 屏幕键盘开关 | `handle_chord` |
| Select + 方向 | 指针微移 16px | `handle_chord` |
| Select + A | 左键单击 | `handle_chord` |
| L1 + ← / ↑ | 上一个标签 | `kx_layout_focus_next(-1)` |
| L1 + → / ↓ | 下一个标签 | `kx_layout_focus_next(1)` |
| L1 + A | 关闭当前窗口 | `kx_layout_close_active` |
| L1 + Y | 启动器 | `kx_ui_launcher_toggle` |
| L1 + X | 缩放模式循环 | `kx_view_toggle_zoom` |
| L1 + B | 标签 / 独占模式 | `kx_layout_set_mode` |
| L1 + Start | 屏幕键盘开关 | 与 Select+Start 等效 |
| L1 + R1 | 当前窗口进入游戏模式 | `kx_game_enter` |
| L1 + Menu | 结束会话 | `kx_server_terminate` |
| L1 + R1 + Menu | 退出游戏模式 | `handle_button` 游戏模式分支 |
| R1 / R2 | 左键 / 右键 | 仅指针模式 |
| R3 | 指针锁定 | `kx_input` |

游戏模式下 `L1`、`Select` 组合键全部让给应用，只有 `L1 + R1 + Menu` 由合成器处理。退出游戏模式后恢复桌面组合键。

每个组合触发时，顶栏中段显示 2 秒状态提示，给出动作名称；提示文本由 LVGL 标签渲染，窗口工作区保持完整。

## 实体键盘与鼠标接入

USB 与蓝牙键盘鼠标由 wlroots 的 libinput 后端热插拔接入。键盘在 `attach_keyboard` 中编译 xkb 键映射，按键在 `handle_keyboard_key` 中先于 seat 分发判断；鼠标由 `wlr_cursor` 驱动，移动、点击与滚轮分别进入 `handle_cursor_motion`、`handle_cursor_button` 与 `handle_cursor_axis`。

### 键盘布局

布局配置位于 `/etc/keynux/keynux.conf`，用户配置覆盖同名项：

| 参数 | 默认 | 作用 |
| --- | --- | --- |
| `keyboard_model` | 空 | xkb 键盘型号，例如 `pc105` |
| `keyboard_layout` | 空 | 布局，例如 `us`、`cn`、`de` |
| `keyboard_variant` | 空 | 变体，例如 `intl`、`nodeadkeys` |
| `keyboard_options` | 空 | 选项，例如 `compose:ralt`、`caps:escape` |

四项留空时依次读取 `XKB_DEFAULT_MODEL`、`XKB_DEFAULT_LAYOUT`、`XKB_DEFAULT_VARIANT`、`XKB_DEFAULT_OPTIONS`，再由 xkbcommon 的系统默认布局兜底。配置在合成器启动和每次键盘接入时写入环境并编译键映射；编译失败时回退系统默认布局，日志记录失败的布局名。布局值同时写入用户配置，设置中心保存其他项时不会丢失。

键盘接入后立即加入 `seat0` 并接收当前活动表面；拔出时移除监听、回落到仍存在的键盘，并更新 seat 能力。输入法抓取键盘期间，按键先转发给输入法；启动器、设置中心等桌面覆盖层接管键盘时跳过输入法转发。

### 界面与桌面快捷键

启动器打开，或当前输出窗口数为零时，方向键、回车、Esc 与翻页键交给 LVGL；设置中心打开时，上下选行、左右调整、A/回车切换、B/Esc 返回启动器；窗口存在且启动器关闭时，按键继续送进应用。游戏模式下键盘事件全部进入游戏表面。

| 按键 | 行为 |
| --- | --- |
| 方向键 | 在启动器 3x3 网格中移动焦点 |
| Enter / KP_Enter / Space | 启动当前条目；首页无窗口时打开启动器 |
| Esc / BackSpace | 关闭启动器 |
| Page Up | 上一页 |
| Page Down / Tab | 下一页 |
| Y / F1 | 首页无窗口时打开启动器；启动器打开时关闭 |
| Alt + Tab | 下一个标签 |
| Alt + Shift + Tab | 上一个标签 |
| Super + Space | 打开或关闭启动器；设置等覆盖层打开时先关闭覆盖层 |
| Super + Enter | 打开终端 |
| Super + Q / Alt + F4 | 关闭当前窗口 |

桌面覆盖层打开时，除 `Super + Space` 外的快捷键让给界面，避免作用到被遮挡的应用。被快捷键消费的按键会同时吞掉释放事件，应用不会收到没有对应按下的释放事件。Alt+Shift+Tab 由 xkb 上报为 `ISO_Left_Tab`，快捷键判断同时识别该符号。

`keynuxctl ui.key <name>` 提供同一套界面按键注入，`name` 取 `left`、`right`、`up`、`down`、`a`、`b`、`x`、`y`、`l1`、`r1`。该命令用于无头自动测试，可脱离实体键盘运行。

### 鼠标

实体鼠标接入后，光标不依赖手柄指针模式：移动即显示 `left_ptr`，点击与滚轮直接投递。客户端调用 `set_cursor` 给出非空光标时使用客户端光标；给出空光标时隐藏。指针离开该客户端并进入另一个客户端或合成器界面时恢复默认光标，避免隐藏状态跨客户端延续。

滚轮在启动器、设置中心、应用管理与网络服务页移动焦点，触控板的高频小增量按 60 ms 节流；鼠标位于客户端区域时轴事件原样投递。左键点击顶部 18px 拖动窗口，点击右下角 18px 缩放，其余位置交给应用。游戏模式隐藏光标并把鼠标事件全部交给游戏表面，退出后恢复。

手柄设备由 `kx_input` 独立枚举，启动时扫描 `/dev/input/event*`，并在 `/dev/input` 上注册 inotify 监听。设备插入时立即打开并登记，拔出或读取到 `ENODEV` 时关闭 fd、释放 `EVIOCGRAB` 并从设备链表移除；2 秒定时扫描作为目录监听失效时的回退方案。蓝牙 HID 手柄由 BlueZ 创建同名 evdev 节点，进入同一条路径。

按键映射同时支持 `BTN_DPAD_*` 与 `ABS_HAT0X/ABS_HAT0Y` 十字帽。hat 轴按 -1、0、1 三态转换为方向键边沿事件，第三方手柄即使只上报 hat 轴也能操作启动器与指针。

## 屏幕键盘

`Select + Start` 启动 `/etc/keynux/keynux.conf` 中的 `osk_command`，默认：

```
wvkbd-mobintl -L 220 -fn "Noto Sans CJK SC 10"
```

wvkbd 是 layer-shell 客户端，使用 `zwp_virtual_keyboard_v1` 注入按键。合成器在启动时创建 `wlr_virtual_keyboard_manager_v1`，收到新虚拟键盘后立即加入 `seat0`，因此键盘输入与物理键盘走同一条分发路径。

再次按下组合键时向该进程发送 `SIGTERM`，输入法退出后图层自动消失；`kx_input` 在 8ms 定时器中回收退出码，避免僵尸进程。

## 中文输入

合成器在进程内实现 `zwp_text_input_v3` 与 `zwp_input_method_v2` 的桥接，输入法不依赖 XIM，也不需要 GTK/Qt 自带输入法模块。模块位于 `src/input/text_input.c`，公共接口在 `include/keynux/text_input.h`。

```mermaid
sequenceDiagram
    participant C as 客户端（foot / GTK / Qt）
    participant K as kx_text_input
    participant I as fcitx5

    C->>K: enable + set_content_type + commit
    K->>I: activate + surrounding_text + content_type + done
    I->>K: commit_string("中文") + commit(serial)
    K->>C: commit_string + done
    C->>C: 把文本插入当前光标位置
```

焦点与生命周期：

- 窗口激活时调用 `kx_text_input_set_focus()`，把活动 surface 交给同客户端的文本输入对象；失焦、切换标签与进入游戏模式时发送 `leave` 并让输入法失活。
- 文本输入焦点独立于物理键盘，屏幕键盘尚未创建时也能激活输入法。
- 输入法接入较晚时，焦点暂存为 `pending_focus`；输入法出现后补发 `enter` 并同步 `surrounding_text`、`text_change_cause` 与 `content_type`。

键盘与候选窗：

- 输入法抓取键盘期间，`seat.c` 先把按键与修饰键转发给 `wlr_input_method_keyboard_grab_v2`；输入法自身虚拟键盘注入的事件不会再送回抓取对象，避免回环。
- 电源键与音量键在输入法之前处理，抓取期间仍可调节音量与休眠；启动器、设置中心、电源菜单或首页接管键盘时暂停输入法转发，关闭后恢复活动窗口。
- 掌机的 `L1` 组合走独立的手柄 evdev 通道，不经过 `wlr_keyboard`，输入法抓取不会影响切标签与关窗口。
- `zwp_input_popup_surface_v2` 候选窗放入 `ime_tree`，按文本光标矩形定位；下方空间不足时翻到光标上方，并限制在输出范围内。

配置与运行环境：

```ini
# /etc/keynux/keynux.conf
ime_command = fcitx5 -d --replace
```

`ime_command` 为空时不启动输入法，无头冒烟使用这一默认值。会话设置 `GTK_IM_MODULE=fcitx`、`QT_IM_MODULE=fcitx`、`XMODIFIERS=@im=fcitx`、`SDL_IM_MODULE=fcitx`；镜像生成 `zh_CN.UTF-8`，默认输入法为 `pinyin`，配置位于 `/etc/xdg/fcitx5/profile`。`keynux-session` 同时纠正 `LANG`、`LC_ALL`、`LC_CTYPE` 中的 `C`/`POSIX` 值，避免高优先级变量把终端退回单字节编码。

QEMU 端到端测试用最小 `input-method-v2` 测试桩验证了 `activate`、`commit_string("中文")` 与 foot 终端落地；真实 fcitx5 的候选窗绘制、候选点击和真机内存占用仍待验证。

## 音量键

音量键属于独立 `gpio-keys-volume` 设备，由 libinput 上报为 `XF86AudioRaiseVolume` / `XF86AudioLowerVolume`。合成器直接转换为：

```sh
wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ 5%+
```

并在顶栏提示当前动作；按键由合成器消费，播放器音量与系统音量保持独立。

## 电源键与合盖

`KEY_POWER` 与 `SW_LID` 由会话处理，`data/power/10-keynux-logind.conf` 让 logind 忽略这两类事件，避免在合成器之前挂起系统。处理入口位于 `seat.c`：

- 桌面下按电源键打开电源菜单，菜单内可选择休眠、重启或关机。
- 游戏模式下按电源键直接休眠，不在游戏画面上叠加菜单。
- `power_key_action = suspend` 时，桌面下也直接休眠。
- 合盖后按 `lid_suspend_delay_ms` 延时休眠，开盖取消尚未执行的延时；`lid_action = ignore` 时只记录状态。

电源菜单的导航使用方向键与 `A` 确认、`B` 关闭，重启与关机需要二次确认。电池状态、阈值和 IPC 命令见 `docs/14-power.md`。
