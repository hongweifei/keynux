# 系统更新

Keynux 的更新路径是“离线签名包 + pacman 单事务安装 + `/etc/keynux` 备份 + 旧包缓存回退”。`keynux-update` 更新根文件系统中的 Keynux 包，引导区保持原状；更新包由本地目录、压缩包或 URL 提供，签名与完整性校验在安装前完成。

## 设计边界

| 项目 | 当前实现 |
| --- | --- |
| 根文件系统 | 单个 ext4 可写根；A/B 分区与只读根列入后续镜像布局 |
| 更新单位 | 一组 `*.pkg.tar.zst`，由 pacman 一次安装 |
| 完整性 | `manifest` 的 OpenSSL SHA-256 签名，包文件逐个 SHA-256 校验 |
| 机型过滤 | `manifest` 的 `devices` 与当前机型比对 |
| 配置保留 | 更新前打包 `/etc/keynux`，回退时恢复 |
| 回退条件 | 旧版本包必须位于 `/var/cache/pacman/pkg`；缓存中缺少旧包时停止更新 |
| 生效方式 | 安装完成后重启会话或整机 |

这套方案利用现有可写根，建立可检查、可回退的更新闭环。A/B 分区与只读根由后续镜像布局实现，本工具保持单根更新范围。

## 更新包

```text
bundle/
├── manifest
├── manifest.sig
└── packages/
    ├── keynux-wm-0.4.0-1-aarch64.pkg.tar.zst
    ├── keynux-session-0.4.0-1-any.pkg.tar.zst
    ├── keynux-devices-0.4.0-1-any.pkg.tar.zst
    ├── keynux-network-0.4.0-1-any.pkg.tar.zst
    ├── keynux-services-0.4.0-1-any.pkg.tar.zst
    ├── keynux-power-0.4.0-1-any.pkg.tar.zst
    ├── keynux-swap-0.4.0-1-any.pkg.tar.zst
    ├── keynux-update-0.4.0-1-any.pkg.tar.zst
    ├── keynux-system-0.4.0-4-any.pkg.tar.zst
    └── keynux-meta-0.4.0-1-any.pkg.tar.zst
```

`keynux-system` 是元包，只依赖并登记 `keynux-devices`、`keynux-network`、`keynux-services`、`keynux-power`、`keynux-swap` 与 `keynux-update`，自身不安装配置文件。拆分后的组件包声明替换 `keynux-system<0.4.0-4`，从旧单体包升级时由同一个 pacman 事务完成文件交接；更新清单需要同时包含六个组件包与 `keynux-system` 元包。

`manifest` 每行一个字段：

```ini
format = 1
version = 0.4.0
channel = stable
devices = rg35xx-h rg35xx-plus rg35xx-sp rg35xx-2024
package = keynux-wm 0.4.0-1 aarch64 keynux-wm-0.4.0-1-aarch64.pkg.tar.zst <sha256>
```

`package` 行固定五个字段：包名、完整版本、架构、文件名、SHA-256。`devices` 为空时适用于全部机型；正式发行包应显式列出支持的机型。

## 签名

发布方持有私钥，设备只保存公钥 `/etc/keynux/update-key.pub`：

```sh
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out update-private.pem
openssl rsa -pubout -in update-private.pem -out update-key.pub
openssl dgst -sha256 -sign update-private.pem -out manifest.sig manifest
```

`keynux-update check` 在存在 `manifest.sig` 时验证签名；缺少签名时校验不通过。开发阶段可使用 `--allow-unsigned` 跳过签名，同时仍校验每个包的 SHA-256 与机型。

## 命令

```sh
# 只检查；输出机型、当前版本、目标版本与包清单
keynux-update check /path/to/bundle

# 预检、备份、安装；--dry-run 完成预检后停止
sudo keynux-update apply --dry-run /path/to/bundle
sudo keynux-update apply --yes /path/to/bundle

# 回退到上一版本
sudo keynux-update rollback

# 查看当前版本、机型、最近更新与回退目录
keynux-update status
```

`apply` 的预检：

- 当前用户为 root。
- `/var` 至少 512MiB 可用空间。
- 电池电量低于 20% 且处于放电状态时拒绝。
- 每个将被替换的包都能在 pacman 缓存中找到旧版本；任一旧包缺失时停止更新，避免出现半更新状态。

## 流程

```mermaid
stateDiagram-v2
    [*] --> 校验
    校验 --> 拒绝: 签名或 SHA-256 失败
    校验 --> 拒绝: 机型不匹配
    校验 --> 预检: 通过
    预检 --> 拒绝: 空间不足或电量过低
    预检 --> 拒绝: 旧包缓存缺失
    预检 --> 备份: 通过
    备份 --> 安装
    安装 --> 完成: pacman 成功
    安装 --> 回退: pacman 失败
    回退 --> [*]
    完成 --> [*]
```

安装前的备份包含：

- `manifest` 与 `manifest.sig`
- 本次包文件与包清单
- `/etc/keynux` 的 tar 包
- 旧版本包名、版本与缓存路径
- 上一次更新的状态文件

状态目录是 `/var/lib/keynux/updates/`，`current` 指向最近一次成功安装的目录。回退时先移除本次新增的包，再安装缓存的旧包，恢复 `/etc/keynux`，最后把 `current` 指回上一状态。

## 失败处理

| 阶段 | 行为 |
| --- | --- |
| 签名、SHA-256、机型校验失败 | 系统文件保持不变 |
| 空间、电量、缓存预检失败 | 系统文件保持不变 |
| pacman 安装失败 | 立即用缓存旧包恢复，并恢复 `/etc/keynux` |
| 安装成功但新版本异常 | 执行 `keynux-update rollback` |
| 回退时缓存被清理 | 命令拒绝执行并报告缺失包，需重新制作对应版本更新包 |

## 与镜像构建的关系

镜像构建仍负责分区、引导链、内核与首次安装。`keynux-update` 只处理已经运行的系统：

- 更新范围仅限根文件系统中的包；8MiB 引导前缀、FAT32 启动分区的 `extlinux.conf` 与 U-Boot 保持原状。
- 如果更新包包含内核包，`pacman` 会更新 `/boot` 下的内核与模块；引导项由镜像构建时写入，升级内核后需要确认 `extlinux.conf` 的 `LINUX` 与 `FDTDIR /dtbs` 仍然有效，且启动分区包含新内核对应的全部机型 DTB。

## 运维建议

- 发布前在 QEMU 镜像中执行一次 `check`、`apply --dry-run` 与真实 `apply`，再执行 `rollback`，确认状态文件与 `/etc/keynux` 都能恢复。
- 保留至少一个旧版本包在 pacman 缓存中；清理缓存会使回退能力失效。
- 公钥放在只读的 `/etc/keynux` 中，私钥离线保管，镜像与仓库仅包含公钥。
- 更新包按机型分别构建；`manifest` 的机型列表与包内容保持一致，避免把带摇杆机型的包用于无摇杆机型。
