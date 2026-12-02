# 游戏串流

Keynux 集成 Moonlight Qt，作为 Sunshine 或 NVIDIA GameStream 的客户端。Moonlight 作为“增强”功能由用户安装，基础镜像不预装；H700 负责解码与显示，PC 负责运行游戏。

## 组成

| 组件 | 作用 |
| --- | --- |
| `moonlight-qt` | 主机发现、配对、应用列表与串流会话 |
| `qt6-wayland` | Qt 6 Wayland 平台插件，避免绕行 XWayland |
| `data/session/profiles/moonlight.conf` | 640x480 下的 Qt 缩放、字体与 SDL Wayland 输出 |
| `data/apps/moonlight.app` | 应用管理中的安装、卸载与启动入口 |

## PC 侧

1. 在 PC 安装 Sunshine，完成 Web 管理页的初始账号设置。
2. 在 Sunshine 的 Applications 页添加要串流的游戏或桌面。
3. 确认 PC 与 H700 在同一局域网，记下 PC 的局域网地址。

## H700 侧

1. 在设置中心连接 Wi-Fi，确认 `keynux-net status` 显示已连接。
2. 打开“应用管理”，在“增强”分类安装 `Moonlight 串流`；安装完成后返回启动器，选择 `Moonlight`。
3. 选择 `Add Host`，输入 PC 的局域网地址。
4. 主机出现在列表后开始配对，Moonlight 显示四位 PIN。
5. 在 PC 的 Sunshine Web 管理页输入 PIN，完成配对。
6. 回到 Moonlight，选择应用开始串流。

配对信息保存在 `~/.config/Moonlight Client.conf`，后续启动不需要重复配对。

## 推荐参数

当前镜像使用软件解码，分辨率与码率对帧率影响最大。建议从以下组合开始：

| 项目 | 建议值 | 说明 |
| --- | --- | --- |
| 分辨率 | 640x480 或 1280x720 | 640x480 最稳；720p 适合文字较多的桌面 |
| 帧率 | 60 FPS | 动作游戏优先；策略游戏可用 30 FPS 降低负载 |
| 码率 | 8–15 Mbps | 局域网 5GHz 下可从 10 Mbps 起调 |
| 视频编码 | H.264 | H.265 在部分 PC 上有更好的压缩率，H700 解码压力更高 |
| 音频 | Stereo | 掌机扬声器与耳机都适用 |

如果出现卡顿，先降分辨率，再降码率，最后降帧率。当前镜像未启用硬件视频解码，H.264 由 CPU 软解，实际瓶颈待真机确认。

## 输入

Moonlight 通过 evdev 读取掌机手柄，配对后按键直接进入串流会话。退出会话使用 Moonlight 的按键组合，具体以串流界面的提示为准。

## 异地组网

PC 与 H700 不在同一局域网时，先用 `docs/21-netmesh.md` 选择 Tailscale 或 EasyTier，让两端加入同一虚拟网络，再在 Moonlight 中填写 PC 在当前组网方式下的虚拟地址。Moonlight 的局域网发现不会跨网段工作，异地域名或公网地址都不替代虚拟地址。

## 故障排查

| 现象 | 检查 |
| --- | --- |
| 找不到主机 | PC 防火墙放行 Sunshine 的 TCP/UDP 端口；确认在同一网段 |
| 配对 PIN 不出现 | 检查 Moonlight 是否被窗口管理器遮挡；用 `keynuxctl state` 确认窗口存在 |
| 有画面无声音 | 检查 PipeWire 与 Moonlight 的音频设备；确认没有静音 |
| 画面卡顿 | 降低分辨率与码率；关闭 PC 侧 HDR 与高帧率 |
| 启动即退出 | 在终端运行 `moonlight` 查看 Qt 平台插件或解码器错误 |
