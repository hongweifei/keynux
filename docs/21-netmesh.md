# 异地组网

异地组网让 H700 与 PC 不在同一局域网时仍能建立虚拟局域网，并把这条连接用于 Moonlight 串流。Keynux 同时集成 Tailscale 与 EasyTier：Tailscale 使用账号与 tailnet 管理设备，EasyTier 使用网络名称与网络密码，不依赖账号体系。两者作为“增强”功能由用户在应用管理中按需安装，网络与蓝牙页分别登记为第 5、6 项，按需要启用其中一种。

```mermaid
flowchart LR
  H700["Keynux H700<br/>Tailscale 或 EasyTier"]
  PC["Windows PC<br/>同一 tailnet 或同一 EasyTier 网络"]
  H700 <-->|虚拟局域网| PC
  H700 -->|Moonlight| PC
```

## 选择

| 方式 | 身份凭据 | 地址来源 | 管理命令 | 适用场景 |
| --- | --- | --- | --- | --- |
| Tailscale | 账号登录或认证密钥 | tailnet 自动分配 `100.64.0.0/10` | `keynux tailnet` | 已有 Tailscale 账号，需要设备列表与 ACL |
| EasyTier | 网络名称与网络密码 | DHCP 自动分配 `10.126.126.0/24` | `keynux easytier` | 不依赖账号，临时组网或自建共享节点 |

两种后端都会创建 TUN 并写入路由。建议同一时间只启用一种，避免默认路由与地址段相互干扰。切换时先停止当前后端，再启动另一种。

## 组成

| 组件 | 作用 |
| --- | --- |
| `tailscale` | Tailscale 守护进程与命令行 |
| `tailscaled.service` | Tailscale 后台节点代理，默认监听 UDP 41641 |
| `keynux-tailnet` | Tailscale 状态、登录、断开、地址与开机自启 |
| `keynux-tailnet.desktop` | 启动器中的 Tailscale 终端入口 |
| `easytier` | 官方 aarch64 静态二进制，包含 `easytier-core` 与 `easytier-cli` |
| `easytier.service` | 读取 `/etc/keynux/easytier.toml` 并维护 EasyTier 守护进程 |
| `keynux-easytier` | EasyTier 配置、启动、停止、地址与开机自启 |
| `keynux-easytier.desktop` | 启动器中的 EasyTier 终端入口 |
| `data/apps/tailnet.app` | 应用管理中的 Tailscale 条目 |
| `data/apps/easytier.app` | 应用管理中的 EasyTier 条目 |

网络与蓝牙页可以启动、停止和设置开机自启。Tailscale 的登录与地址查看在“异地组网”应用内完成；EasyTier 的网络名称、密码与共享节点也在对应应用内配置。

两个后端不进入基础镜像。首次使用前，在“应用管理”的“增强”分类安装对应的“异地组网”条目；安装完成后，`keynux-tailnet`、`keynux-easytier` 与 `tailscaled.service`、`easytier.service` 才具备可执行文件。后续在同一界面按 START 更新已安装的增强功能。

## Tailscale

Tailscale 基于 WireGuard，两端登录同一个 tailnet 后自动完成 NAT 穿透与地址分配。它需要 Tailscale 账号；设备、ACL 与认证密钥都在 Tailscale 管理台维护。

### H700 配置

1. 在设置中心进入“网络与蓝牙”，选择 `Tailscale`，按 A 启动；按 Y 设置开机自启。
2. 从启动器打开 Tailscale 的“异地组网”条目，选择浏览器授权登录，或使用认证密钥登录。
3. 登录成功后，菜单显示 `Tailscale：已连接，地址 100.x.y.z`。
4. 脚本化登录时，在 Tailscale 管理台的 Settings → Keys 生成认证密钥，然后执行：

```sh
keynux tailnet up tskey-auth-xxxxxxxx
keynux tailnet status
keynux tailnet ip
```

登录状态保存在 `/var/lib/tailscale/tailscaled.state`，后续启动不需要重复授权。`keynux tailnet down` 断开当前连接但保留登录状态；`keynux tailnet enable` 设置开机自启。

## EasyTier

EasyTier 两端使用相同的网络名称与网络密码，通过公共共享节点 `tcp://public.easytier.cn:11010` 发现彼此。NAT 穿透成功时直接连接，失败时由共享节点中继；不需要公网 IP 或路由器端口映射。

```mermaid
flowchart LR
  H700["Keynux H700<br/>easytier-core<br/>虚拟地址 10.126.126.x"]
  PC["Windows PC<br/>EasyTier<br/>虚拟地址 10.126.126.y"]
  RELAY["公共共享节点<br/>public.easytier.cn:11010"]
  H700 <-->|虚拟局域网| PC
  H700 <-->|发现与中继| RELAY
  PC <-->|发现与中继| RELAY
```

### H700 配置

1. 在设置中心进入“网络与蓝牙”，选择 `EasyTier`，按 A 启动；按 Y 设置开机自启。首次启动前需要先写入配置。
2. 从启动器打开 EasyTier 的“异地组网”条目，选择“创建或修改网络配置”，依次输入网络名称、网络密码与共享节点；共享节点直接回车使用默认值。
3. 配置完成后选择“启动或重连”。菜单显示 `异地组网：已连接，地址 10.126.126.x` 时表示已经取得虚拟地址。
4. 也可以使用命令行完成同样操作：

```sh
keynux easytier config my-net '替换为强密码' tcp://public.easytier.cn:11010
keynux easytier up
keynux easytier status
```

`keynux easytier ip` 只输出本机虚拟地址，适合脚本读取。`keynux easytier down` 停止服务并保留配置；`keynux easytier enable` 设置开机自启并立即启动。

配置保存在 `/etc/keynux/easytier.toml`，权限为 600。文件包含网络密码，不要提交到仓库或发送到公开渠道。网络名称与网络密码必须与 PC 完全一致，包括大小写。

## PC 配置

Tailscale：在 PC 安装 Tailscale 并登录同一账号，在管理台确认 PC 与 H700 属于同一个 tailnet。用 `tailscale ip -4` 查看 PC 的 Tailscale IPv4 地址。

EasyTier：在 PC 安装 EasyTier 官方 Windows 客户端，新建网络并填写与 H700 相同的网络名称、网络密码和共享节点。使用命令行时：

```powershell
easytier-core -d --network-name my-net --network-secret "替换为强密码" -p tcp://public.easytier.cn:11010
```

`-d` 让 EasyTier 自动分配虚拟地址。启动后用客户端界面或 `easytier-cli -o json node info` 查看 PC 的虚拟地址，返回 JSON 中的 `ipv4_addr` 通常属于 `10.126.126.0/24`。

## Moonlight 串流

1. 在 PC 的 Sunshine 中确认已启用串流，并允许 Sunshine 的 TCP 与 UDP 端口通过防火墙。
2. 在 H700 打开 Moonlight，选择“手动添加主机”，输入 PC 在当前组网方式下的虚拟地址：Tailscale 使用 `100.x.y.z`，EasyTier 使用 `10.126.126.x`。
3. 选择主机并启动串流。Moonlight 的局域网发现不会跨网段工作，异地连接必须手动添加地址。

Tailscale 在中继时显示 `via DERP`，延迟高于直连；EasyTier 在同一局域网会尝试直连，跨网络时优先 NAT 穿透，失败后经共享节点中继。

## 验证

Tailscale：

```sh
keynux tailnet status
tailscale ping <PC 的 Tailscale 地址>
```

EasyTier：

```sh
keynux easytier status
easytier-cli peer list
ping -c 3 <PC 的 EasyTier 地址>
```

`ping` 或 `tailscale ping` 返回成功表示虚拟局域网已经建立；随后在 Moonlight 中启动串流，观察画面与声音。

## 故障排查

| 现象 | 处理 |
| --- | --- |
| 网络与蓝牙页显示未安装 | 安装对应软件包 `tailscale` 或 `easytier`，或重新构建包含该包的镜像 |
| Tailscale 显示“服务运行，尚未登录” | 执行 `keynux tailnet up` 完成浏览器授权，或使用认证密钥登录 |
| Tailscale 无法连接 | 确认两端登录同一 tailnet，检查管理台 ACL 是否允许双方互访 |
| EasyTier 显示“尚未配置” | 执行 `keynux easytier config <名称> <密码> [共享节点]` |
| EasyTier 显示“服务运行，等待地址” | 检查共享节点是否可达、两端网络名称与密码是否一致；查看 `systemctl status easytier.service` 与 `journalctl -u easytier.service` |
| EasyTier `peer list` 为空 | 确认 PC 已启动 EasyTier，且两端使用同一个共享节点；检查 TCP/UDP 11010 是否被网络阻断 |
| Moonlight 找不到主机 | 手动添加 PC 的虚拟地址；确认 Sunshine 监听并放行对应虚拟接口 |
| 延迟明显偏高 | 当前可能走中继；Tailscale 检查 DERP 路径，EasyTier 检查 UDP 连通性或改用自建共享节点 |

## 安全边界

Tailscale 的访问控制由 tailnet 与 ACL 决定，建议只允许 H700 访问需要串流的 PC。认证密钥只用于首次登录，登录状态保存在本机。

EasyTier 以网络名称与网络密码识别同一网络，没有中心化账号、设备列表与 ACL。密码泄露等同于网络访问权泄露，应使用足够长的随机密码，并只通过可信渠道分发。公共共享节点负责发现与中继，不掌握网络密码；需要更强隐私与可控性时，可以自建共享节点，并把 `[[peer]]` 的地址改为自建节点。

两种方式都不保证每次都能直连，实际路径由 NAT 条件决定。

## 回归

`tests/tailnet.sh` 覆盖 Tailscale 的服务启动、认证密钥、地址、断开与开机自启；`tests/easytier.sh` 覆盖 EasyTier 的配置写入、服务启动、地址查询、停止、开机自启、非法节点地址与未知命令。两个测试都使用伪造的 `systemctl` 与对应客户端，不创建真实 TUN，也不连接公共共享节点。
