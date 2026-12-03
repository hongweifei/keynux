# 应用适配

Keynux 的桌面应用运行在 640x480 的掌机输出上，输入以虚拟指针、实体键盘和屏幕键盘为主。应用适配集中在三处：启动器识别应用画像、`keynux-launch` 注入环境、应用专用配置文件。应用自身仍以普通 Wayland 或 XWayland 客户端运行，合成器不修改其内部布局。

## 启动链

```mermaid
flowchart LR
    D[".desktop<br/>Exec / Terminal / X-Keynux-Profile"] --> S["启动器扫描<br/>ui_apps.c"]
    S --> I["命令名或显式画像"]
    I --> L["keynux-launch<br/>默认环境 + 画像"]
    L --> P["/etc/keynux/profiles/*.conf"]
    P --> A["应用进程"]
    S -->|终端应用| F["foot -e 命令"]
    F --> L
```

启动器扫描 `.desktop` 时去掉 `%f`、`%u` 等字段码；`Terminal=true` 的项包装为 `foot -e <命令>`。画像按以下顺序确定：

1. `.desktop` 中的 `X-Keynux-Profile=`；
2. 终端项中 `foot -e` 后面的命令名；
3. `Exec` 的第一个可执行命令名；`env NAME=VALUE` 前缀会跳过；
4. 带版本号的命令回退到主画像，例如 `gimp-2.10` 使用 `gimp.conf`。

启动器把外部应用统一交给 `keynux-launch`。画像名只允许字母、数字、点、下划线与连字符；包含路径分隔符的名字会被忽略。`keynux-launch` 不存在时，启动器退回直接执行原命令，保证在普通桌面环境预览时仍可启动。

`keynux-launch` 默认注入一组环境变量，再加载 `/etc/keynux/profiles/<画像>.conf`，最后执行应用。画像目录可以用 `KEYNUX_PROFILE_DIR` 覆盖，便于测试与便携部署。

## 画像

首批应用各有一份画像：

| 应用 | 画像 | 关键设置 |
| --- | --- | --- |
| Firefox | `firefox.conf` | Gecko Wayland，1.2 倍字体 |
| Thunderbird | `thunderbird.conf` | Gecko Wayland，1.2 倍字体 |
| mpv | `mpv.conf` | `MPV_HOME` 指向系统配置，Wayland 输出 |
| VLC | `vlc.conf` | Qt Wayland 优先、X11 回退，1 倍控件 |
| Kodi | `kodi.conf` | SDL Wayland 与 GLES |
| GIMP | `gimp.conf` | GTK 1 倍控件与字体，避免工具箱裁切 |
| LibreOffice | `libreoffice.conf` | GTK3 后端与 1 倍控件 |
| htop | `htop.conf` | 专用 `HTOPRC` 与 256 色终端 |

仓库还保留 `chromium`、`wine`、`retroarch` 三份画像。LibreOffice 的包名为 `libreoffice-fresh`，实际命令为 `libreoffice`，画像按命令名匹配。

画像文件是 shell 变量赋值，需要 `export` 的变量已经显式导出。默认值包括 `GDK_SCALE=1`、`GDK_DPI_SCALE=1.25`、`QT_SCALE_FACTOR=1`、`QT_FONT_DPI=120` 与 `SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=1`；应用画像按需覆盖。

## 专用配置

`keynux-session` 安装两份应用配置：

| 文件 | 安装位置 | 用途 |
| --- | --- | --- |
| `data/session/apps/mpv/mpv.conf` | `/etc/keynux/apps/mpv/mpv.conf` | `vo=gpu`、Wayland GPU 上下文、`hwdec=auto-safe`、28px OSD 与 64MiB 缓存 |
| `data/session/apps/htoprc` | `/etc/keynux/apps/htoprc` | 隐藏内核线程与用户线程，紧凑标题栏与两列仪表 |

mpv 画像设置 `MPV_HOME=/etc/keynux/apps/mpv`，htop 画像设置 `HTOPRC=/etc/keynux/apps/htoprc`。两份配置由 `keynux-session` 包安装，升级镜像时随包更新。

## 小屏与输入

- GUI 应用保持 1 倍控件，字体按画像放大；避免 2 倍界面尺度造成 320x240 逻辑画布。
- 指针模式由 R3 锁定，Select 短按进入限时指针模式；A 执行左键，B 执行右键，R1/R2 提供按住点击。
- 屏幕键盘由 Select+Start 或 L1+Start 打开，中文输入走合成器内的 `text-input-v3` 桥接。
- Kodi 使用 GLES 与 Wayland 输出；Firefox、Thunderbird、VLC 优先 Wayland，X11 作为回退。
- 桌面应用当前通过指针与键盘事件操作。原始手柄事件直接透传给应用尚未实现，Kodi 等应用按指针与键盘路径使用。

## 验收

```sh
sh tests/app-profiles.sh
```

测试覆盖 32 项：全部画像语法、按命令名加载、版本化命令回退、Firefox 字体缩放与 Wayland 导出、Chromium 缩放参数导出、VLC 后端导出、htop 与 mpv 专用路径、越界画像名拒绝、mpv 配置与 Wayland 输出，以及 PortMaster 与 OldBits Hub 的 Wayland SDL 后端。

交叉编译随 `ninja -C build-device` 完成。QEMU 冒烟保持 66 项通过，启动器内置项与窗口生命周期不受画像改动影响。

## 当前边界

- 画像与专用配置已静态验证；Firefox、Thunderbird、VLC、Kodi、GIMP、LibreOffice 与 htop 的真实启动、内存占用和画面可读性仍需在真实镜像与 H700 上验收。
- 应用内的手柄导航依赖各应用自身的 Wayland/X11 输入支持；合成器不注入原始手柄设备。
- mpv 与 htop 使用只读系统配置，应用内修改的临时设置不会写回 `/etc`。
