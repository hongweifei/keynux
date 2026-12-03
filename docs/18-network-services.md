# 网络与蓝牙服务管理

Keynux 用一张系统级登记表管理常用的网络与蓝牙服务。图形界面与 `keynux-service` 命令读取同一张表，启停与开机自启只对表内的 systemd 单元生效，不接受任意单元名。

首批登记七项服务：

| 编号 | 服务 | systemd 单元 | 软件包 | 端口 | 用途 |
| --- | --- | --- | --- | --- | --- |
| `ssh` | SSH | `sshd.service` | `openssh` | 22 | 远程终端登录 |
| `samba` | Samba | `smb.service` | `samba-keynux` | 445 | 局域网文件共享 |
| `vnc` | VNC | `wayvnc.service` | `wayvnc-keynux` | 5900 | 远程桌面 |
| `dlna` | DLNA | `minidlna.service` | `minidlna-keynux` | 8200 | 媒体共享 |
| `tailscale` | Tailscale | `tailscaled.service` | `tailscale` | 41641 | 异地组网 |
| `easytier` | EasyTier | `easytier.service` | `easytier` | 11010 | 异地组网 |
| `bluetooth` | 蓝牙 | `bluetooth.service` | `bluez-keynux` | - | 蓝牙设备 |

登记表位于 `/etc/keynux/services.conf`，源文件是 `data/network/services.conf`。每行使用 `|` 分隔：编号、名称、单元、软件包、端口、说明。编号只允许小写字母、数字与连字符；单元只允许 systemd 单元名字符。

Tailscale 与 EasyTier 在登记表中只负责守护进程的启停与开机自启；两个包属于“增强”分类，未安装时服务页把对应项显示为不可用。Tailscale 的登录、地址与断开由 `keynux-tailnet` 完成，EasyTier 的网络名称、密码、共享节点、地址与重连由 `keynux-easytier` 完成。完整流程见 `docs/21-netmesh.md`。

蓝牙同样属于“增强”分类，由 `bluez-keynux` 提供 `bluetooth.service`、`keynux-bt`、控制器配置与 UHID 模块。未安装时服务页显示“未安装”和包名；安装后无需重启桌面，按 X 刷新即可读取服务状态。蓝牙控制器与设备的管理由 `keynux-bt` 完成，`keynux bluetooth` 是产品入口。

## 文件共享、远程桌面与媒体共享

Samba、VNC、DLNA 的基础软件包不随镜像安装，应用管理中的“Samba 共享”“VNC 远程桌面”“DLNA 媒体共享”分别安装 `samba-keynux`、`wayvnc-keynux`、`minidlna-keynux`。三个集成包依赖对应的 Arch 官方包，并提供 Keynux 的配置与 systemd 单元。

| 集成包 | 依赖 | 提供 | 默认行为 |
| --- | --- | --- | --- |
| `samba-keynux` | `samba` | `/etc/samba/smb.conf` | 共享当前用户的 `/home/%U`，写入需要认证 |
| `wayvnc-keynux` | `wayvnc`、`systemd` | `/usr/lib/systemd/system/wayvnc.service` | 在 `127.0.0.1:5900` 提供 VNC |
| `minidlna-keynux` | `minidlna`、`systemd` | `/etc/keynux/minidlna.conf`、`minidlna.service` 覆盖 | 以只读方式共享 `/roms` |

Samba 的共享需要单独设置 Samba 密码，系统账户密码不会自动同步：

```sh
sudo smbpasswd -a keynux
```

默认共享名为 `keynux`，路径是 `/home/keynux`，只有 `keynux` 账户可读写，来宾访问被拒绝。需要调整共享目录、权限或增加用户时，编辑 `/etc/samba/smb.conf` 后执行 `sudo systemctl restart smb.service`。

WayVNC 只监听回环地址，VNC 协议本身不设置密码，局域网设备无法直接连接。远程访问先建立 SSH 隧道，再用 VNC 客户端连接本机 5900 端口：

```sh
ssh -L 5900:127.0.0.1:5900 keynux@<设备地址>
vncviewer 127.0.0.1:5900
```

`wayvnc.service` 以 `keynux` 用户连接 `$XDG_RUNTIME_DIR/wayland-0`，在桌面会话启动后运行；停止服务即关闭远程桌面。需要局域网直连时，应自行修改单元中的监听地址，并配置 `enable_auth`、证书与密码，或改用 `enable_pam`。

MiniDLNA 只索引 `/roms`，不共享 `/home`，媒体库缓存位于 `/var/cache/minidlna`。默认服务名为 `Keynux`，端口 8200；电视或播放器通过 DLNA 发现后即可浏览 `/roms` 下的音频、视频与图片。修改 `/etc/keynux/minidlna.conf` 后执行 `sudo systemctl restart minidlna.service`，首次索引大目录需要等待扫描完成。

## 权限边界

```mermaid
flowchart LR
    UI[设置中心<br/>网络与蓝牙页] --> CLIENT[服务客户端<br/>services_client]
    CLIENT --> CLI[keynux-service]
    TERM[终端] --> CLI
    CLI -->|只读| SYS[systemctl<br/>is-active / is-enabled]
    CLI -->|sudo -n| ROOT[systemctl<br/>start / stop / enable / disable]
    ROOT --> UNIT[登记表内的 systemd 单元]
```

状态读取不需要 root：`keynux-service` 以当前用户执行 `systemctl cat`、`is-active --quiet` 与 `is-enabled --quiet`。启停与开机自启通过 `sudo -n systemctl` 执行，依赖镜像中 `%wheel ALL=(ALL) NOPASSWD: ALL` 的既有策略。图形界面经 `services_client` 调用 `keynux-service`，界面文件不拼装 systemctl 命令，也不接受用户输入的单元名。

`keynux-service` 先按编号查表，再使用表中的单元执行动作。未登记的编号、包含路径片段的编号与未安装的单元都会被拒绝；因此界面与命令都不能越过登记表操作 `systemd`。

## 命令行

```sh
# 列出登记表中的服务、运行状态、开机状态与端口
keynux-service list

# 机器可读输出：编号、名称、端口、单元、已安装、运行、开机自启、说明
keynux-service --plain list

keynux-service status ssh
keynux-service start ssh
keynux-service stop ssh
keynux-service enable ssh
keynux-service disable ssh
keynux-service restart ssh
```

`KEYNUX_SERVICES_CONF` 可以覆盖登记表路径，`KEYNUX_SYSTEMCTL` 可以覆盖 systemctl 命令，`KEYNUX_SUDO` 可以覆盖提权前缀。后两项用于测试注入；正常运行不需要设置。

## 图形界面

设置中心第 9 行是“网络与蓝牙”。进入后显示七项服务的名称、单元、端口、运行状态与开机自启状态。未安装的服务显示“未安装”，并给出对应软件包名。

| 按键 | 动作 |
| --- | --- |
| 上 / 下 | 移动焦点 |
| A | 启动或停止当前服务 |
| Y | 设置或取消开机自启 |
| X | 重新读取状态 |
| L1 / R1 | 上一页 / 下一页（登记项超过 6 项时） |
| B | 返回设置中心 |

服务操作以异步命令执行，界面在操作期间显示“操作进行中”，随后重新读取状态并给出顶栏提示。设置页从第 9 行进入，关闭网络与蓝牙页后回到设置中心；IPC 直接打开时关闭后回到启动器。

## SSH 默认策略

`openssh` 随镜像安装，`sshd.service` 保持默认关闭。用户在“网络服务”页按 A 启动 SSH 后，才在 22 端口监听；按 Y 可设置开机自启。SSH 登录使用系统账户密码，镜像默认账户 `keynux` 的初始密码是 `keynux`，首次启用后应立即修改：

```sh
passwd
```

Keynux 不在启动阶段自动开启 SSH，也不写入 `authorized_keys`。需要公钥登录时，由用户在 `~/.ssh/authorized_keys` 中自行配置，并在 `/etc/ssh/sshd_config.d/` 中调整认证策略。

## 测试

`tests/services.sh` 使用假 systemctl 覆盖登记表解析、状态读取、启停、开机自启、未安装服务与非法编号，共 18 项。QEMU 冒烟新增 7 项，验证设置第 9 行进入、登记表 7 项、默认焦点 SSH、安装状态读取、刷新、返回设置中心与返回启动器。

真实镜像中还应验证：

1. 未安装 Samba、VNC、DLNA 时界面显示“未安装”，A/Y 不执行 systemctl。
2. 安装对应软件包后，界面无需重启即可通过 X 刷新出单元。
3. 启动 SSH 后从同一局域网登录，停止后端口关闭。
4. 设置开机自启后重启，服务随系统启动；取消后重启不再启动。

## 文件

| 路径 | 作用 |
| --- | --- |
| `data/network/services.conf` | 服务登记表 |
| `data/network/keynux-service` | 命令行与状态查询 |
| `data/network/keynux-tailnet` | Tailscale 登录、状态与地址查询 |
| `data/network/keynux-easytier` | EasyTier 配置、状态与地址查询 |
| `packages/bluez-keynux/PKGBUILD` | 蓝牙前端、控制器配置、UHID 与服务启用 |
| `packages/samba-keynux/PKGBUILD` | Samba 共享配置集成包 |
| `packages/wayvnc-keynux/PKGBUILD` | WayVNC 系统级服务单元集成包 |
| `packages/minidlna-keynux/PKGBUILD` | MiniDLNA 配置与服务覆盖集成包 |
| `data/services/smb.conf` | Samba 共享配置 |
| `data/services/wayvnc.service` | WayVNC 系统级单元 |
| `data/services/minidlna.conf` | MiniDLNA 媒体目录配置 |
| `data/services/minidlna.service.d.conf` | MiniDLNA 单元覆盖 |
| `src/ui/services_client.c` | 读取 `keynux-service --plain list`、解析状态并提交动作 |
| `src/ui/ui_services.c` | 图形服务页：LVGL 行、焦点与提示 |
| `src/ui/ui_settings.c` | 设置中心第 9 行入口 |
| `src/ipc/commands.c` | `services.*` IPC 命令分发 |
| `src/ipc/state.c` | 服务状态字段序列化 |
| `tests/services.sh` | 命令行回归 |
| `tests/tailnet.sh` | Tailscale 登录与状态回归 |
| `tests/easytier.sh` | EasyTier 配置、状态与启停回归 |
| `tests/smoke.sh` | QEMU 冒烟断言 |
