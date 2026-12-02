# 内存交换

Keynux 面向 1GB 内存的 H700 掌机。默认配置同时启用 zram 与磁盘交换文件：zram 承担主要换出压力，磁盘交换文件在 zram 用尽后提供后备容量。

## 默认行为

| 项目 | 默认值 | 说明 |
| --- | --- | --- |
| zram 容量 | 物理内存的 50%，限制在 256–1024 MiB | 1GB 机型约 487 MiB |
| zram 压缩 | `zstd`，失败回退 `lzo-rle` | 内核已内建两种算法 |
| zram 优先级 | 100 | 内核优先使用 zram |
| 磁盘交换文件 | `/swapfile`，512 MiB | 首次启动创建，权限 600 |
| 磁盘交换优先级 | 10 | zram 用尽后才使用 |
| `vm.swappiness` | 100 | 鼓励匿名页进入交换 |

`keynux-swap.service` 在 `multi-user.target` 阶段、`keynux.service` 之前运行，依次配置 zram 与交换文件。服务幂等：已激活的设备会跳过，重复启动不会重新格式化。

```mermaid
flowchart TB
    B["systemd 启动<br/>multi-user.target"] --> S["keynux-swap.service"]
    S --> Z["zram0<br/>50% 内存，zstd，优先级 100"]
    S --> F["/swapfile<br/>512 MiB，优先级 10"]
    Z --> M["压缩后的匿名页"]
    F --> D["SD 卡根分区"]
```

## 配置

配置文件为 `/etc/keynux/swap.conf`：

```sh
ZRAM_PERCENT=50
ZRAM_MIN_MB=256
ZRAM_MAX_MB=1024
ZRAM_ALGORITHM=zstd
ZRAM_PRIORITY=100

SWAPFILE=/swapfile
SWAPFILE_MB=512
SWAPFILE_PRIORITY=10
```

修改后执行：

```sh
sudo systemctl restart keynux-swap
```

已经激活的 zram 不会因为配置变化自动调整容量；需要先 `swapoff` 再重启服务。已经存在的 `/swapfile` 也不会按新的 `SWAPFILE_MB` 重建，调整容量需要先停用交换并删除旧文件。`SWAPFILE_MB=0` 或 `SWAPFILE=` 可关闭磁盘交换，仅保留 zram；已经激活的交换文件需要手动 `swapoff`。

`keynux-system` 包安装脚本会启用 `keynux-swap.service`，镜像构建脚本也会在 `configure_system` 中显式启用。服务文件位于 `/usr/lib/systemd/system/keynux-swap.service`。

## 容量与优先级

zram 的优先级高于磁盘交换文件。内核会先压缩匿名页到 zram，zram 写满后才落到 `/swapfile`。交换文件位于 SD 卡根分区，容量固定，读写在内存压力大时发生；它不用于休眠，系统也不提供 hibernation。

首次启动时服务用 `fallocate` 创建 `/swapfile`，再执行 `mkswap` 与 `swapon`。如果根分区剩余空间不足，服务会失败并保留 zram；可以减小 `SWAPFILE_MB` 或关闭磁盘交换。

## 验收

```sh
sh tests/swap.sh
```

静态测试覆盖脚本语法、配置值、服务依赖、安装声明与 `swappiness`，共 16 项。

QEMU 实测使用 1GB 内存：

```text
NAME       TYPE       SIZE  PRIO
/dev/zram0 partition  487M   100
/swapfile  file       512M    10

NAME       ALGORITHM DISKSIZE DATA COMPR
/dev/zram0 zstd          487M   4K   64B
```

服务重复启动保持幂等，`free -m` 显示总交换容量约 999 MiB。真实 H700 的 SD 卡写入延迟、长期磨损与内存压力表现仍需真机验收。

## 当前边界

- zram 容量在服务启动时确定，运行中修改配置需要手动重建交换设备。
- 磁盘交换文件是低优先级后备，不替代 zram；SD 卡上的频繁换入换出会增加写入。
- 服务不负责休眠镜像；H700 的休眠与恢复仍由 logind 与电源管理路径处理。
- 真实镜像的首次启动时间与根分区余量需要在烧录后检查。
