# U-Boot 与 BL31 构建

H700 的引导链由两段组成：

1. `bl31.bin`：ARM Trusted Firmware 2.15.0，平台 `sun50i_h616`。
2. `u-boot-sunxi-with-spl.bin`：U-Boot 2026.10，含 SPL、U-Boot、BL31 与 H700 设备树。

两种 U-Boot 只差 DRAM 配置：

| 变体 | DRAM 类型 | AXP717 DCDC3 | 适用 |
| --- | --- | --- | --- |
| `lpddr4` | LPDDR4 | 1.1V | RG35XX Plus、SP、2024、H 的常见批次 |
| `lpddr3` | LPDDR3 | 1.2V | 早期 H700 批次 |

上机时先烧 `lpddr4`。SPL 没有任何输出、屏幕全黑时换 `lpddr3`。两者的 SPL 头部相同，差别在 DRAM 训练参数与 DCDC3 电压，不能在运行时自动切换。

## 文件

- `anbernic_rg35xx_h700_lpddr4_defconfig`、`anbernic_rg35xx_h700_lpddr3_defconfig`：来自 ROCKNIX H700 的 U-Boot 配置，`BOOTDELAY=0`、`EFI_LOADER=n`，保留 `distro_bootcmd` 与 extlinux 支持。
- `0001-sunxi-axp717-charge-only-boot.patch`：AXP717 在仅接 USB 供电时关机回到充电状态，按键开机不受影响。
- `0001-sunxi-Don-t-enable-referenced-regulators.patch`：ATF 不主动使能被引用的稳压器，避免上电时序问题。
- `build.sh`：从源码包构建 ATF 与两种 U-Boot，产物写入 `dist/`。

## 构建

```sh
chmod +x packages/u-boot-keynux/build.sh
./packages/u-boot-keynux/build.sh
```

脚本从 GitHub 下载 `v2026.10` 与 `v2.15.0`，在 `work/uboot/` 下解压、打补丁、交叉编译。需要 `aarch64-linux-gnu-gcc`、`bison`、`flex`、`swig`、`libssl-dev`、`uuid-dev`。

源码包校验和：

| 文件 | SHA-256 |
| --- | --- |
| `u-boot-v2026.10.tar.gz` | `f943a88389c8fd70a6b0d061a88267465e143c7ca6ea2b75837ab20f5b60c739` |
| `atf-v2.15.0.tar.gz` | `67b772aaa58218712c062ccd103f1d53cf74d9543e251f20ac037a6dbf821a10` |

## 烧录

U-Boot 写入 SD 卡的 8KiB 偏移，不覆盖分区表：

```sh
sudo dd if=dist/u-boot-sunxi-with-spl-lpddr4.bin of=/dev/sdX bs=1k seek=8 conv=fsync,notrunc
```

`build-image.sh` 通过 `KEYNUX_UBOOT` 接收同一文件；未指定时保留原卡前 8MiB。

## 产物

| 文件 | 大小 | SHA-256 |
| --- | --- | --- |
| `u-boot-sunxi-with-spl-lpddr4.bin` | 626KB | `e694063d0e497d7bab10c35975a2aa3a36fdd03e5353895ef52385edad247fe1` |
| `u-boot-sunxi-with-spl-lpddr3.bin` | 626KB | `be95c52a1833b8f77ff4af886d98193b43d189a758985dd3a26bde717ff425d1` |

FIT 内含 506.7KiB 的 U-Boot 与 40.1KiB 的 BL31，加载地址分别为 `0x4a000000` 与 `0x40000000`。

## 许可

U-Boot 为 GPL-2.0-or-later，ATF 为 BSD-3-Clause。配置文件与补丁来自 ROCKNIX，遵循其 GPL-2.0 许可。分发二进制时随附对应源码与许可文本。

## 边界

两种二进制均未在真实 H700 上验证。首次上机先用 ROCKNIX 确认设备能正常启动并记录 `vdd-dram` 电压：

```sh
for r in /sys/class/regulator/regulator.*/; do
  [ "$(cat "$r/name" 2>/dev/null)" = vdd-dram ] && cat "$r/microvolts"
done
```

`1100000` 对应 LPDDR4，`1200000` 对应 LPDDR3。
