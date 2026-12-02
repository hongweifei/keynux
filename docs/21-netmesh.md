# 异地组网

异地组网让 H700 与 PC 不在同一局域网时仍能建立点对点连接。Keynux 采用 Tailscale：它基于 WireGuard，自动完成 NAT 穿透，不需要公网 IP、路由器端口映射或固定地址。两端登录同一个 tailnet 后，Moonlight 直接填写 PC 的 Tailscale IPv4 地址即可串流。

## 组成

| 组件 | 作用 |
| --- | --- |
| `tailscale` | 守护进程、命令行与登录状态 |
| `tailscaled.service` | 后台节点代理，默认监听 UDP 41641 |
| `keynux-tailnet` | 状态、登录、断开、地址与开机自启的封装命令 |
| `keynux-tailnet.desktop` | 启动器中的“异地组网”终端入口 |
| `data/apps/tailnet.app` | 应用管理中的安装、卸载与启动入口 |

网络服务页把 Tailscale 作为第 5 项登记服务，可以启动、停止和设置开机自启；登录与地址查看在“异地组网”应用内完成。

## PC 侧

1. 在 PC 安装 Tailscale，登录账号。
2. 在 Tailscale 管理台确认 PC 与 H700 属于同一个 tailnet。
3. 记录 PC 的 Tailscale IPv4 地址：`tailscale ip -4`。
4. 在 PC 防火墙放行 Sunshine 的 TCP 与 UDP 端口，允许来自 Tailscale 接口的连接。

## H700 侧

1. 在设置中心进入“网络服务”，选择 `Tailscale`，按 A 启动；按 Y 设置开机自启。
2. 回到启动器，打开“异地组网”。
3. 选择“浏览器授权登录”，终端会显示登录地址与二维码；在 PC 浏览器打开地址并完成授权。
4. 登录成功后，菜单显示 `Tailscale：已连接，地址 100.x.y.z`。
5. 需要脚本化登录时，在 Tailscale 管理台的 Settings → Keys 生成认证密钥，选择“使用认证密钥登录”粘贴，或执行：

```sh
keynux tailnet up tskey-auth-xxxxxxxx
```

登录状态保存在 `/var/lib/tailscale/tailscaled.state`，后续启动不需要重复授权。`keynux tailnet status` 查看状态，`keynux tailnet ip` 输出本机地址，`keynux tailnet down` 断开当前连接但保留登录状态。

## Moonlight 配对

1. 在 Moonlight 中选择 `Add Host`。
2. 输入 PC 的 Tailscale IPv4 地址，不要输入公网地址或路由器映射地址。
3. 按 `docs/20-streaming.md` 完成 PIN 配对与串流参数设置。

如果 tailnet 启用了 MagicDNS，也可以直接输入 PC 的 Tailscale 主机名。两端不在同一局域网时，Moonlight 的发现广播不会跨网段工作，必须手动添加主机。

## 验证

在 H700 上执行：

```sh
keynux tailnet status
tailscale ping <PC 的 Tailscale 地址>
```

`tailscale ping` 返回 `pong` 表示节点间已经建立路径；如果显示 `via DERP`，说明当前走中继，延迟会高于直连。随后在 Moonlight 中启动串流，观察画面与声音。

## 故障排查

| 现象 | 检查 |
| --- | --- |
| 网络服务页显示 Tailscale 未安装 | 安装 `tailscale` 软件包，或使用应用管理安装“异地组网” |
| 服务运行但显示尚未登录 | 打开“异地组网”完成浏览器授权，或使用认证密钥登录 |
| `tailscale ping` 超时 | 确认两端登录同一 tailnet，检查 ACL 是否允许双方互访 |
| 一直走 DERP 中继 | 当前网络阻止 UDP 直连；检查防火墙与 NAT 类型，必要时接受中继延迟 |
| Moonlight 找不到主机 | 手动添加 PC 的 Tailscale 地址；确认 Sunshine 监听并放行 Tailscale 接口 |
| 登录后地址变化 | 在管理台为设备设置易记的主机名，并使用 MagicDNS 名称访问 |

## 安全边界

- tailnet 的访问控制由 Tailscale 管理台的 ACL 决定，建议只允许 H700 访问需要串流的 PC。
- 认证密钥只用于首次登录，按设备或用途单独生成；泄露后在管理台吊销。
- 设备长期离线可能触发密钥过期；需要在管理台关闭该设备的 key expiry，或重新登录。
- 异地组网只负责网络可达性，不改变 Moonlight 的配对、编码与解码流程；H700 的软件解码性能仍受串流分辨率与码率影响。
