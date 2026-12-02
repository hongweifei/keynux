# 系统更新

Keynux 的更新路径是“离线签名包 + 启动分区事务 + pacman 单事务安装 + `/etc/keynux` 备份 + 旧包缓存回退”。`keynux-update` 同时管理根文件系统与启动分区：安装前备份 `/boot` 与当前内核模块，安装后规范化 DTB 布局并校验，校验失败时恢复启动分区与旧包。

启动分区 p1 在运行时通过 `/etc/fstab` 挂载到 `/boot`。内核包安装的 `Image`、厂商 DTB 先写入 p1；`keynux-boot commit` 以平台厂商目录 `dtbs/<平台厂商目录>/` 为规范来源，重建扁平 DTB 与 U-Boot 别名，确保 U-Boot 读取的文件与本次内核一致。

## 设计边界

| 项目 | 当前实现 |
| --- | --- |
| 根文件系统 | 单个 ext4 可写根；A/B 分区与只读根列入后续镜像布局 |
| 启动分区 | p1 FAT32，运行时挂载到 `/boot`；`LABEL=KEYNUX_BOOT` |
| 更新单位 | 一组 `*.pkg.tar.zst`，由 pacman 一次安装 |
| 启动事务 | `keynux-boot begin` 备份 `/boot` 与当前模块；`commit` 规范化并校验；`abort` 恢复 |
| 完整性 | `manifest` 的 OpenSSL SHA-256 签名，包文件逐个 SHA-256 校验 |
| 机型过滤 | `manifest` 的 `devices` 与当前机型比对 |
| 配置保留 | 更新前打包 `/etc/keynux`，回退时恢复 |
| 回退条件 | 旧版本包必须位于 `/var/cache/pacman/pkg`；缓存中缺少旧包时停止更新 |
| 断电恢复 | `keynux-boot-recover.service` 在图形会话前恢复未完成事务 |
| 生效方式 | 含内核或启动文件的更新在重启整机后生效；仅用户态包可重启会话 |

这套方案利用现有可写根，把启动分区纳入可检查、可回退的更新闭环。单根布局的 A/B 切换由后续镜像布局实现，本工具处理当前单根系统的启动一致性与断电恢复。

启动分区挂载与恢复服务随镜像发布；旧镜像不执行就地迁移，需要重新构建镜像，或手动写入 `/etc/fstab` 并启用 `keynux-boot-recover.service` 后再使用新更新器。

## 更新包

```text
bundle/
├── manifest
├── manifest.sig
└── packages/
    ├── keynux-wm-0.4.0-1-aarch64.pkg.tar.zst
    ├── keynux-session-0.4.0-1-any.pkg.tar.zst
    ├── keynux-devices-0.4.0-1-any.pkg.tar.zst
    ├── keynux-boot-0.4.0-1-any.pkg.tar.zst
    ├── keynux-network-0.4.0-1-any.pkg.tar.zst
    ├── keynux-services-0.4.0-1-any.pkg.tar.zst
    ├── keynux-power-0.4.0-1-any.pkg.tar.zst
    ├── keynux-swap-0.4.0-1-any.pkg.tar.zst
    ├── keynux-update-0.4.0-1-any.pkg.tar.zst
    ├── keynux-system-0.4.0-5-any.pkg.tar.zst
    └── keynux-meta-0.4.0-1-any.pkg.tar.zst
```

`keynux-system` 是元包，依赖并登记 `keynux-boot`、`keynux-devices`、`keynux-network`、`keynux-services`、`keynux-power`、`keynux-swap` 与 `keynux-update`，自身不安装配置文件。更新清单需要同时包含组件包与 `keynux-system` 元包。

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

# 查看当前版本、机型、启动分区与回退目录
keynux-update status
```

`apply` 的预检：

- 当前用户为 root。
- `/var` 至少 512MiB 可用空间。
- 电池电量低于 20% 且处于放电状态时拒绝。
- 每个将被替换的包都能在 pacman 缓存中找到旧版本；任一旧包缺失时停止更新，避免出现半更新状态。
- `/boot` 未挂载时由 `keynux-boot begin` 挂载；挂载失败时停止更新。

## 流程

```mermaid
stateDiagram-v2
    [*] --> 校验
    校验 --> 拒绝: 签名或 SHA-256 失败
    校验 --> 拒绝: 机型不匹配
    校验 --> 预检: 通过
    预检 --> 拒绝: 空间不足或电量过低
    预检 --> 拒绝: 旧包缓存缺失
    预检 --> 备份启动分区: 通过
    备份启动分区 --> 安装
    安装 --> 回退: pacman 失败
    安装 --> 规范化与校验: pacman 成功
    规范化与校验 --> 回退: DTB 或 extlinux 校验失败
    规范化与校验 --> 完成: 校验通过
    回退 --> [*]
    完成 --> [*]
```

安装前的备份包含：

- `manifest` 与 `manifest.sig`
- 本次包文件与包清单
- `/etc/keynux` 的 tar 包
- 旧版本包名、版本与缓存路径
- 上一次更新的状态文件
- `/boot` 的 `Image`、`dtbs/`、`extlinux/` 与 initramfs
- 当前内核的 `/usr/lib/modules/<release>` 硬链接快照

状态目录是 `/var/lib/keynux/updates/`，`current` 指向最近一次成功安装的目录。启动分区状态目录是 `/var/lib/keynux/boot/`，`pending` 表示未完成事务，`rollback` 表示上一代启动文件。

回退时先用 `keynux-boot rollback` 恢复启动分区与旧模块，再移除本次新增的包、安装缓存的旧包并恢复 `/etc/keynux`，最后把 `current` 指回上一状态。回退完成后需要重启，正在运行的内核才会与恢复后的 `Image`、模块一致。

## 失败处理

| 阶段 | 行为 |
| --- | --- |
| 签名、SHA-256、机型校验失败 | 系统文件保持不变 |
| 空间、电量、缓存预检失败 | 系统文件保持不变 |
| 启动分区备份失败 | 更新未开始，系统文件保持不变 |
| pacman 安装失败 | 先执行 `keynux-boot abort` 恢复启动分区，再用缓存旧包恢复并还原 `/etc/keynux` |
| DTB、扁平目录或 `extlinux.conf` 校验失败 | 按安装失败处理，恢复旧包与启动分区 |
| 安装成功但新版本异常 | 执行 `keynux-update rollback` |
| 回退时缓存被清理 | 命令拒绝执行并报告缺失包，需重新制作对应版本更新包 |
| 更新中断电 | 下次启动由 `keynux-boot recover` 恢复 `pending` 中的启动文件与模块 |

`keynux-boot commit` 以平台厂商目录 `dtbs/<平台厂商目录>/` 为规范来源。内核包只安装厂商目录，提交时重建扁平 `dtbs/<dtb>` 与 `aliases` 中的 U-Boot 文件名，避免 U-Boot 继续读取上一代 DTB。校验覆盖 `Image`、`extlinux.conf` 的 `LINUX`、`FDTDIR` 与根分区参数，以及当前平台机型描述中的 DTB、厂商目录和别名。

## 与镜像构建的关系

镜像构建负责分区、引导链、内核与首次安装。`keynux-update` 处理已经运行的系统：

- p1 在 `/etc/fstab` 中通过 `LABEL=KEYNUX_BOOT` 挂载到 `/boot`，更新器可以直接备份与恢复启动分区。
- 8MiB 引导前缀与 U-Boot 保持原状；U-Boot 更新仍由镜像或独立引导链流程完成。
- 内核包安装到 p1 的 `/boot/Image` 与 `/boot/dtbs/<平台厂商目录>/`；模块安装到 p2 的 `/usr/lib/modules/<release>/`。
- 镜像构建使用同一套机型描述校验启动分区；运行时 `keynux-boot` 使用安装到 `/usr/lib/keynux/device-profile.sh` 的字段解析库。

## 运维建议

- 发布前在 QEMU 镜像中执行一次 `check`、`apply --dry-run`、真实 `apply` 与 `rollback`，确认启动分区、模块与 `/etc/keynux` 都能恢复。
- 保留至少一个旧版本包在 pacman 缓存中；清理缓存会使回退能力失效。
- 公钥放在只读的 `/etc/keynux` 中，私钥离线保管，镜像与仓库仅包含公钥。
- 更新包按机型分别构建；`manifest` 的机型列表与包内容保持一致，避免把带摇杆机型的包用于无摇杆机型。
- 断电恢复只保证启动分区与当前内核模块回到更新前状态；根文件系统可能停留在部分安装状态，重启后应重新执行更新或回退。
