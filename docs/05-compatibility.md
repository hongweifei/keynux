# 兼容性

## XWayland

合成器创建 `wlr_xwayland` 时启用惰性启动：第一个 X11 客户端连接时才启动 XWayland；X11 需求出现时再加载 XWayland。1GB 设备上这部分节省约 30MB。

工作方式：

| 环节 | 行为 |
| --- | --- |
| X11 客户端连接 | wlroots 启动 XWayland，并把窗口封装为 `wlr_xwayland_surface` |
| 普通窗口 | 进入标签管理，尺寸由合成器下发 |
| `override_redirect` 表面 | 加入 `overlay_tree`，按客户端坐标定位，用于菜单与工具提示 |
| 关闭 | 会话退出时随合成器一起结束 |

需要调试时用 `DISPLAY=:0` 直接连接合成器内的 XWayland，`xeyes`、`xdpyinfo` 可直接验证。

## 缩放环境

640x480 上把界面尺度设为 2 倍会得到 320x240 的逻辑分辨率，按钮与菜单会被裁切，应避免使用该组合。默认策略是 **1 倍界面尺度 + 提升字体 DPI**，让文字可读且布局保持完整。

`keynux-launch` 注入的默认值：

| 变量 | 默认 | 效果 |
| --- | --- | --- |
| `GDK_SCALE` | `1` | GTK 控件保持 1 倍 |
| `GDK_DPI_SCALE` | `1.25` | 字体放大约 25% |
| `QT_SCALE_FACTOR` | `1` | Qt 控件保持 1 倍 |
| `QT_FONT_DPI` | `120` | 字体从 96 DPI 提升到 120 DPI |
| `QT_AUTO_SCREEN_SCALE_FACTOR` | `0` | 关闭 Qt 自行推断缩放，避免与合成器冲突 |
| `WINIT_X11_SCALE_FACTOR` | `1` | Rust/winit 程序保持一致 |
| `SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY` | `1` | SDL 使用输出的物理像素 |

按应用类型的调整建议：

| 类型 | 建议 | 说明 |
| --- | --- | --- |
| GTK4 / libadwaita | 默认值 | 头部栏在 640 宽下空间较紧，可在画像中设 `GDK_DPI_SCALE=1.1` |
| Qt6 | 默认值 | 部分应用需 `QT_ENABLE_HIGHDPI_SCALING=0` 关闭自动缩放 |
| Electron | 追加 `--force-device-scale-factor=1` | 默认按屏幕 DPI 推断，可能放大过度 |
| Chromium | 追加 `--force-device-scale-factor=1 --window-size=640,480` | 与 Electron 相同 |
| Java (Swing/JavaFX) | 追加 `-Dsun.java2d.uiScale=1` | 默认使用系统 DPI |
| 旧 X11 程序 | `L1 + X` 切到 `fit` | 只在客户端忽略尺寸约束时使用 |

画像文件位于 `/etc/keynux/profiles/<命令名>.conf`，由 `keynux-launch` 按命令名自动加载；显式指定用 `KEYNUX_PROFILE=<名字>`，画像目录可用 `KEYNUX_PROFILE_DIR` 覆盖。仓库为 Firefox、Thunderbird、mpv、VLC、Kodi、GIMP、LibreOffice、htop 各提供一份画像，并保留 `chromium`、`wine`、`retroarch` 三份通用画像。

启动器扫描 `.desktop` 后统一把外部应用交给 `keynux-launch`，终端应用从 `foot -e` 后面的命令推断画像。`.desktop` 可以用 `X-Keynux-Profile=` 显式指定画像；带版本号的命令会回退到主画像。详细链路见 `docs/16-app-adaptation.md`。

## 强制缩放的适用边界

`wp_viewporter` 已经提供给客户端。客户端自行声明缩放时画面最清晰；合成器的 `fit` / `stretch` 用于客户端未声明缩放的场景，会将已经渲染的大尺寸缓冲区缩小，清晰度随之下降。两条路径共存：

```mermaid
flowchart LR
    C["客户端支持 viewporter"] --> V["自行按 640x480 渲染<br/>清晰"]
    C2["客户端忽略尺寸约束"] --> O["合成器离屏重采样<br/>fit / stretch"]
```

## Wine 与 Windows 程序

H700 是 ARM 平台，Windows 程序需要两层转换：

| 目标 | 路径 | 预期 |
| --- | --- | --- |
| 32 位 x86 小游戏 | box86 + Wine | 2D 与轻量 3D 可用，性能约为原生的一半 |
| 64 位 x86 程序 | FEX-Emu + Wine x86_64 | 可运行，加载较慢，内存占用较高；默认 zram 与交换文件提供后备容量 |
| ARM64 Windows 程序 | Wine ARM64 | 生态有限，按实际需求评估 |

`wine` 画像关闭 DPI 感知，由合成器统一处理缩放；Wine 的虚拟桌面模式建议设为 `640x480`，减少游戏按 800x600 渲染后的重采样。

模拟器与原生游戏优先使用 RetroArch 的原生 Wayland 后端，帧率与内存占用都显著优于经过转换的 Windows 版本。

## 音频

| 组件 | 配置 |
| --- | --- |
| PipeWire + WirePlumber | 用户级服务，随会话启动 |
| 音量键 | 合成器调用 `wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%+` |
| 蓝牙耳机 | 安装应用管理的“蓝牙”（`bluez-keynux`）后，`keynux-bt pair <MAC>` 配对并信任 |
| 麦克风 | H700 机型无内置麦克风，需 USB 声卡 |

## 输入法与文字输入

- 屏幕键盘默认加载 `wvkbd-mobintl`，提供英文、数字与符号布局。
- 中文输入由合成器内的 `kx_text_input` 桥接 `zwp_text_input_v3` 与 `zwp_input_method_v2`，不经过 XIM，也不依赖 GTK/Qt 自带输入法模块。`fcitx5`、`fcitx5-chinese-addons`、`fcitx5-gtk`、`fcitx5-qt` 随镜像安装，`ime_command = fcitx5 -d --replace` 随会话启动，默认输入法为拼音。
- 会话设置 `GTK_IM_MODULE=fcitx`、`QT_IM_MODULE=fcitx`、`XMODIFIERS=@im=fcitx`、`SDL_IM_MODULE=fcitx`；镜像生成 `zh_CN.UTF-8` 并写入 `/etc/locale.conf`，终端以 UTF-8 处理中文。
- QEMU 最小输入法测试桩已完成 `activate`、`commit_string("中文")` 到 foot 终端文件落地的端到端验证；真实 fcitx5 的候选窗、候选点击与真机内存占用待验证。1GB 内存下常驻 fcitx5 约占用 40MB，属于可接受范围。
- 物理键盘可通过 USB-C 转接或蓝牙接入，走与虚拟键盘相同的 `wlr_keyboard` 路径。

## 应用适配情况

| 应用 | 状态 | 说明 |
| --- | --- | --- |
| foot | 已验证 | 无头后端下完成标签切换与关闭联调 |
| wvkbd | 已验证 | layer-shell 图层正确映射，退出后焦点回退到活动窗口 |
| RetroArch | 待真机 | 使用 `wayland` 视频驱动与 `sdl2` 音频驱动 |
| Firefox | 待真机 | 画像启用 Wayland 与 1.2 倍字体；1GB 内存下建议限制标签数量 |
| Thunderbird | 待真机 | 与 Firefox 共用 Gecko Wayland 与 1.2 倍字体 |
| Chromium | 待真机 | Ozone Wayland，1.2 倍渲染缩放 |
| mpv | 待真机 | `MPV_HOME` 使用系统配置，`gpu-context=wayland` 与 `hwdec=auto-safe` |
| VLC | 待真机 | Qt Wayland 优先、X11 回退，1 倍控件与 110 DPI |
| Kodi | 待真机 | SDL Wayland 与 GLES，适配 Panfrost |
| GIMP | 待真机 | GTK 1 倍控件与字体，避免工具箱被裁切 |
| LibreOffice | 待真机 | `SAL_USE_VCLPLUGIN=gtk3`，1 倍控件 |
| htop | 待真机 | `HTOPRC` 使用 640x480 紧凑配置 |
| Wine (box86/FEX) | 待真机 | 见上节预期 |
| 传统 X11 工具（xterm、xeyes） | 待真机 | 验证 XWayland 链路 |
