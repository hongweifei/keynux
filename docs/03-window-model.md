# 窗口模型

## 显示层级

场景树按创建顺序自下而上排列：

```mermaid
flowchart TB
    UI["kx_ui->tree<br/>顶栏 28px + 覆盖层（首页 / 启动器 / 设置）"]
    OVERLAY["overlay_tree<br/>XWayland 弹出层与未管理表面"]
    IME["ime_tree<br/>输入法候选窗"]
    LAYER["layer_tree<br/>layer-shell 客户端（wvkbd、通知）"]
    VIEWS["view_tree<br/>应用窗口，同一时刻仅一个可见"]
    UI --> OVERLAY --> IME --> LAYER --> VIEWS
```

- `view_tree`：每个标签对应一个 scene 节点，未激活节点保持禁用状态；XDG 弹层作为对应父窗口的子节点，跟随父窗口移动。
- `layer_tree`：屏幕键盘与通知驻留于此，`exclusive_zone` 为 0，覆盖在应用之上，应用布局保持原状。
- `ime_tree`：`zwp_input_popup_surface_v2` 候选窗与输入法自身窗口加入这里，位于窗口与 layer-shell 之上、桌面 UI 之下，避免遮挡顶栏与启动器。
- `overlay_tree`：XWayland 的菜单、工具提示等 override-redirect 表面加入这里；`kx_ui->tree` 也放在这里，内部再分顶栏与覆盖层两个 `wlr_scene_buffer`。
- 顶栏与覆盖层是两个独立 surface：顶栏高 28px，宽度等于输出宽度；覆盖层高 `输出高度 - 28`。每个输出各自拥有一套，坐标相互独立。

## 输入法窗口

输入法框架可能在 Wayland 下创建普通 `xdg_toplevel`，也可能通过 XWayland 创建 X11 窗口。`kx_role_is_input_method()` 按 app_id/class 与标题识别 fcitx5、IBus、Kimpanel、Sogou、Rime 等输入法，命中的窗口执行以下处理：

- 不加入 `server->views`、不进入标签布局、不获取键盘焦点，避免截获应用输入。
- 场景节点重挂到 `ime_tree`，关闭合成器绘制的边框。
- 窗口尺寸达到输出的 75% 时保持隐藏，只保留输入法文本提交能力；小尺寸候选窗定位到工作区底部居中。
- XDG 弹层由 `popup.c` 挂到父窗口的场景树，并按输出边界约束；`xdg_popup` 不再被丢弃，也不会被误当成新标签。
- layer-shell 输入法表面（namespace 含 `fcitx`、`ibus`、`input-method`、`kimpanel`）铺满输出时隐藏场景节点，避免形成第二层黑底；屏幕键盘仍按 namespace 单独识别。

这样 fcitx5 classicui 即使在缺少弹层承载时回退到全屏窗口，也不会再形成覆盖桌面的黑层。

## 标签模型

| 模式 | 行为 | 适用场景 |
| --- | --- | --- |
| `tabbed`（默认） | 新窗口成为新标签，旧标签保留在后台，L1+方向键切换 | 终端 + 浏览器 + 音乐播放器并行 |
| `kiosk` | 新窗口打开时关闭既有窗口，全屏独占 | 模拟器、视频播放、单任务专注 |

两种模式均让窗口覆盖工作区，区别在于多窗口是否共存；实体鼠标可在窗口顶部 18px 拖动，在右下角 18px 缩放，其余位置的事件交给应用。

```mermaid
stateDiagram-v2
    [*] --> 待配置: xdg_toplevel / xwayland 表面创建
    待配置 --> 已配置: 首帧提交，下发工作区尺寸
    已配置 --> 已映射: map
    已映射 --> 活动标签: 聚焦（旧标签转后台）
    活动标签 --> 后台: 切换标签
    后台 --> 活动标签: 切回
    活动标签 --> 已销毁: 关闭或客户端退出
    后台 --> 已销毁: 关闭
    已销毁 --> [*]
```

顶栏常驻。内屏 640x480 时窗口工作区为 `640x452`；外接 1280x720 时为 `1280x692`。顶栏从左到右显示 `KEYNUX`、当前输出的窗口标签和 `HH:MM`；窗口数为零时标签区显示“桌面”。活动标签以蓝色胶囊高亮，标签宽度按窗口数量均分并限制在 52–148px，超出时按 UTF-8 边界截断并追加省略号。

关闭活动标签后，焦点落在原位置右侧的标签；右侧为空时回退到最左侧。切换标签时不叠加遮罩，客户端首帧直接呈现。

## 首页

窗口数为零且启动器关闭时，覆盖层显示首页：

- `KEYNUX` 小标识、`Keynux` 大标题、`掌上 Linux 工作台` 副标题。
- 一张提示卡：`按 L1 + Y 打开启动器`，副行 `L1 + X 切换缩放模式`。
- 底部一行输出尺寸与窗口模型说明，尺寸随当前输出变化。

首页在第一个窗口映射时隐藏，最后一个窗口关闭后重新显示。

## 窗口几何

- 所有视图的尺寸固定为输出工作区，首次 configure 在 `base->initialized` 之后下发，避免 `wlr_xdg_surface_schedule_configure` 的初始化断言。
- XWayland 表面按 `override_redirect` 区分：普通窗口进入标签管理，弹出菜单直接加入 `overlay_tree` 并按客户端给出的坐标定位。
- 客户端的最小/最大尺寸约束在合成器侧忽略，保证小屏上始终可读。
- 合成器声明服务端装饰（`xdg-decoration`），客户端仅提交窗口内容，标题栏由合成器绘制；窗口边框由四条 `wlr_scene_rect` 描边，活动窗口蓝色、非活动灰色。
- 外接输出宽度达到 1000px 时，同一工作区的多个窗口并排铺开，每个窗口获得等宽列；内屏始终只显示当前活动窗口。

## 强制缩放

`wp_viewporter` 由客户端驱动：合成器提供全局接口，客户端用它声明缓冲区的目标尺寸。缓冲尺寸由客户端控制；合成器需要改变显示尺寸时，在合成器侧重采样。

Keynux 的实现路径：

```mermaid
flowchart LR
    S["客户端表面<br/>例如 1280x960"] --> T["wlr_texture_from_buffer"]
    T --> R["离屏渲染到 ARGB8888 缓冲<br/>目标尺寸 = 视口尺寸"]
    R --> B["wlr_scene_buffer<br/>filter = bilinear"]
    B --> O["输出工作区"]
```

| 模式 | 视口 | 说明 |
| --- | --- | --- |
| `native` | 工作区尺寸 | 客户端按小屏自行布局，清晰度最高，默认 |
| `fit` | 等比缩放到工作区内 | 保持比例并保留边距，适合按 1280x960 设计的旧程序 |
| `stretch` | 拉伸至工作区 | 比例失真，仅在 `fit` 的边距影响操作时使用 |

代价与边界：

- 每次表面提交都要额外一次离屏渲染，CPU 与带宽开销约为直接合成的 1.8 倍；仅在 `fit` / `stretch` 下发生。
- 渲染器必须支持 `ARGB8888` 的 dmabuf 分配。pixman 后端缺少该能力时自动退回 `native` 并记录一条错误，程序继续可用。
- 缩放对文字锐度的影响明显；默认模式是 `native`。

`L1 + X` 在三种模式间循环，`keynuxctl zoom.set fit` 可精确指定，状态随标签保存在视图对象中。

## 焦点与键盘

`kx_server_focus_view` 做三项处理：激活 xdg_toplevel（或 XWayland 的 `activate`）、把该视图的 surface 交给 seat、把场景节点提到可见位置。键盘事件经 `wlr_seat_keyboard_notify_key` 投递给持有键盘焦点的表面。

layer-shell 表面映射时，若声明了键盘交互（`keyboard_interactive` 非 `none`），焦点临时转给它；屏幕键盘收起后焦点回到活动标签。

启动器打开，或当前输出窗口数为零时，按键先交给 LVGL 焦点组；关闭启动器且存在窗口后恢复窗口快捷键。鼠标落在覆盖层范围内时也先交给 LVGL。实体键盘的方向键、Enter、Esc、Page Up/Down 与 Y/F1 映射见 `docs/02-input-and-keys.md`。

## 启动器

`L1 + Y` 打开 3x3 网格，每页最多 9 个条目，应用总数上限 96。条目来自以下目录的 `.desktop` 文件：

- `~/.local/share/applications`
- `/usr/local/share/applications`
- `/usr/share/applications`

固定加入“终端”，执行 `foot` 或配置中的 `terminal`；固定加入“设置”，执行内部标记 `__keynux_settings__`，由合成器内部处理。解析 `Name[zh_CN]`、`Exec`、`Comment`、`NoDisplay`、`Terminal`，清理 `%U`、`%f` 等字段码；`Terminal=true` 的条目包一层 `foot -e`。

| 操作 | 行为 |
| --- | --- |
| 方向键 / 实体键盘方向键 | 移动选中格；左右跨页 |
| L1 / R1、Page Up / Page Down | 上一页 / 下一页 |
| A / Enter / Space | 启动当前条目，关闭启动器 |
| B / Esc | 关闭启动器 |
| 鼠标左键 | 点击卡片启动 |

启动器与首页共用同一个覆盖层 surface，切换时只改可见性，复用现有显示。翻页重建当前页卡片，选中项交给 LVGL 焦点组高亮。启动器打开时按 X 在应用与游戏库之间切换；首页无窗口时按 X 直接打开游戏库。

界面统一使用 FreeType 渲染的 Noto Sans CJK 子集。内屏字号为 12/16/24/40px；输出高度达到 600px 时改用 18/24/36/60px，按 1.5 倍排版。文本宽度与截断按 UTF-8 字符边界计算，截断位置落在完整字符边界。

## 设置中心

设置中心是启动器内的固定条目，复用启动器与首页的同一个覆盖层 surface。打开后启动器隐藏，关闭后返回启动器；游戏模式下保持关闭。

```mermaid
stateDiagram-v2
    [*] --> 启动器: L1 + Y
    启动器 --> 设置中心: 选中“设置”按 A
    设置中心 --> 启动器: B / Y
    设置中心 --> 设置中心: ↑/↓ 选行，←/→ 或 A 调整
```

首批设置项：

| 行 | 可选值 | 生效方式 |
| --- | --- | --- |
| 窗口布局 | 标签 / 独占 | `kx_layout_set_mode()` 立即重排 |
| 缩放模式 | 原生 / 适应 / 拉伸 | 遍历当前视图调用 `kx_view_set_scale_mode()`；渲染器不支持离屏缩放时按既有逻辑回退 `native` |
| 指针死区 | 0.02–0.40，步长 0.02 | 输入层每帧读取 `server->config`，立即生效 |
| 指针曲线 | 0.8–3.0，步长 0.1 | 同上 |
| 指针最高速度 | 300–1800 px/s，步长 100 | 同上 |
| 交换 X / Y | 开 / 关 | 同上，作用于实体 X/Y 与内核上报的交换 |
| 长按选择 | 1.0–5.0 s，步长 0.25 | 单选 Select 进入短时指针模式的持续时间 |
| 应用管理 | 打开 | 打开全屏应用管理覆盖层；返回时回到设置中心 |
| 网络与蓝牙 | 打开 | 打开全屏网络与蓝牙服务覆盖层；返回时回到设置中心 |

每次调整立即应用，并通过 `kx_config_save()` 原子写入用户配置：优先 `$XDG_CONFIG_HOME/keynux/keynux.conf`，未设置时使用 `~/.config/keynux/keynux.conf`。启动时先加载 `-c` 指定的系统配置，再加载该用户配置覆盖；设置中心保存完整配置快照，系统文件保持只读。保存失败时界面仍保留本次运行时修改，并在顶栏提示。

`settings` 状态字段供自动验收：`open` 是设置页可见性，`focus` 是当前行，`count` 是行数。`keynuxctl settings.open` / `settings.close` 可直接打开与关闭。

## 应用管理

应用管理是覆盖在桌面上的全屏页面，与设置中心共用覆盖层 surface。启动器内置“应用管理”，设置中心第 8 行也可进入；从设置进入时按 B 返回设置，从启动器进入时按 B 返回启动器。游戏模式下不打开。

## 网络与蓝牙服务

网络与蓝牙服务页同样覆盖桌面，与设置中心共用覆盖层 surface。入口是设置中心第 9 行“网络与蓝牙”，关闭后回到设置中心；IPC `services.open` 进入时关闭后回到启动器。页面只展示 `data/network/services.conf` 登记的服务，首批为 SSH、Samba、VNC、DLNA、Tailscale、EasyTier 与蓝牙，每页 6 行。

| 按键 | 动作 |
| --- | --- |
| 上 / 下、L1 / R1 | 移动焦点与翻页 |
| A | 启动或停止当前服务 |
| Y | 设置或取消开机自启 |
| X | 重新读取状态 |
| B | 返回设置中心或启动器 |

服务页通过 `keynux-service --plain list` 读取状态，动作交给 `keynux-service start/stop/enable/disable`。未安装的服务显示“未安装”和软件包名，不执行动作。状态读取不需要 root，动作依赖镜像中 `%wheel` 的 `sudo -n` 策略；图形界面不直接调用 systemctl，也不能操作登记表之外的单元。

```mermaid
stateDiagram-v2
    [*] --> 应用列表: 启动器或设置中心打开
    应用列表 --> 确认: A
    确认 --> 应用列表: B
    确认 --> 任务中: A
    任务中 --> 应用列表: 状态回到 idle / failed
    应用列表 --> 应用列表: X 刷新 / Y 切换已安装与全部 / L1 R1 翻页
    应用列表 --> 启动器: B（从启动器进入）
    应用列表 --> 设置中心: B（从设置进入）
```

列表每页 5 行，最多 64 项，按类别与名称排序。已安装项显示版本和“卸载”，未安装项显示“安装”。页面只读取应用清单与任务状态，安装和卸载交给 `keynux-pkg --no-wait`，界面不持有 root，也不直接调用 pacman。

确认框是覆盖层根节点的独立子对象，覆盖全屏并拦截指针；A 确认，B 取消。任务提交后，界面每 500 毫秒读取 `/run/keynux/pkg.status`；状态从 `running` 回到 `idle` 或 `failed` 时刷新清单并提示结果。超过 5 秒没有状态更新时提示服务未响应。

系统核心更新不进入应用管理：`keynux-*`、`linux-keynux`、`wlroots-0.20`、`pacman`、`systemd`、`seatd`、`sudo` 与 `polkit` 由服务拒绝安装和卸载，核心升级继续走 `keynux-update` 的离线签名包。

## IPC 协议

Unix 套接字路径 `$XDG_RUNTIME_DIR/keynux-$WAYLAND_DISPLAY.sock`，单请求单连接，请求与响应都是单行 JSON。产品入口 `keynux open` 与 `keynux state` 只转发到这里的命令，不新增协议。

| 命令 | 参数 | 响应 |
| --- | --- | --- |
| `state` | 无 | 视图数量、布局、机型、标签列表、启动器（含游戏库）、设置中心、缩放、指针与键盘状态 |
| `tab.next` / `tab.prev` | 无 | 新活动标签序号 |
| `tab.activate` | `index` | 结果 |
| `tab.close` | 无 | 结果 |
| `layout.set` | `kiosk` / `tabbed` | 结果 |
| `zoom.set` | `native` / `fit` / `stretch` | 结果 |
| `zoom.toggle` | 无 | 新缩放模式 |
| `launcher.toggle` / `launcher.reload` | 无 | 结果 |
| `launcher.games` / `launcher.apps` | 无 | 打开或切换到游戏库 / 应用列表 |
| `settings.open` / `settings.close` | 无 | 打开或关闭设置中心，关闭后返回启动器 |
| `apps.open` / `apps.close` | 无 | 打开或关闭应用管理，关闭后返回启动器 |
| `apps.reload` | 无 | 重新读取应用清单 |
| `apps.install` / `apps.remove` | `package` | 提交安装或卸载任务；后台执行，状态由 `apps.state` 查询 |
| `apps.state` | 无 | 返回完整状态对象 |
| `services.open` / `services.close` | 无 | 打开或关闭网络服务页，关闭后返回启动器 |
| `services.reload` | 无 | 重新读取登记表与服务状态 |
| `services.start` / `services.stop` / `services.enable` / `services.disable` | `id` | 对登记项执行动作；后台执行，状态由 `services.state` 查询 |
| `services.state` | 无 | 返回完整状态对象 |
| `ui.key` | `key`，取 `left` / `right` / `up` / `down` / `a` / `b` / `x` / `y` / `l1` / `r1` | 结果，注入一次界面按键 |
| `kb.toggle` / `kb.hide` | 无 | 键盘可见状态 |
| `view.launch` | `exec` | 结果（派生进程后返回状态） |
| `screenshot` | `path` | 把聚焦输出写成 PPM，返回状态 |
| `screenshot.output` | `index path` | 把指定输出写成 PPM，返回状态 |
| `output.focus` | `index` | 切换聚焦输出 |
| `session.quit` | 无 | 会话退出 |

请求示例：

```json
{"cmd":"zoom.set","mode":"fit"}
```

响应示例：

```json
{"ok":true,"views":2,"layout":"tabbed","tabBar":true,"osk":false,"pointer":false,"device":{"id":"rg35xx-h","name":"Anbernic RG35XX H","width":640,"height":480,"panel":"anbernic,rg35xx-plus-rev6-panel","stick":true},"launcher":{"open":true,"games":false,"page":0,"focus":1,"count":2,"total":2,"pages":1},"settings":{"open":false,"focus":0,"count":9},"apps":{"open":false,"focus":0,"count":8,"page":0,"pages":2,"busy":false,"installedOnly":false,"state":"","message":""},"services":{"open":false,"focus":0,"count":4,"page":0,"pages":1,"busy":false,"id":"ssh","active":false,"enabled":false,"installed":true,"message":""},"game":{"active":false,"title":""},"active":1,"tabs":[{"title":"foot","zoom":"fit","active":true}]}
```

`launcher` 字段用于自动验收：`open` 表示可见性，`games` 表示当前显示游戏库，`page` 从 0 开始，`focus` 是当前页内的槽位，`count` 是当前页卡片数，`total` 是应用总数，`pages` 是总页数。翻页后 `focus` 会回到 0；启动或关闭启动器时 `count` 与 `total` 保持不变。`settings` 字段独立表示设置中心：`open` 为可见性，`focus` 为当前行，`count` 为设置行数；设置页打开时 `launcher.open` 为 `false`。`apps` 字段表示应用管理：`open` 为可见性，`focus` 为页内行号，`count` 为过滤后的应用数，`page` 从 0 开始，`pages` 为总页数，`busy` 表示任务进行中，`installedOnly` 表示“已安装”筛选，`state` 与 `message` 来自最近一次任务状态。`services` 字段表示网络服务：`open` 为可见性，`focus` 为页内行号，`count` 为登记项数，`page` 与 `pages` 为分页，`busy` 表示操作进行中，`id`、`active`、`enabled`、`installed` 是当前焦点项，`message` 来自最近一次操作或错误。

除显式错误外，所有命令的响应都是同一种状态对象，脚本可以只发一条命令就刷新全部界面状态。

`keynuxctl` 是协议的最小客户端，会话脚本用它实现开机自启、切换默认布局与关机前的清理。
