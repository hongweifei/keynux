#!/bin/sh
# 构建侧入口：字段解析位于 data/boot/，运行时包安装同一份文件。
#
# 该文件被 build-image.sh 与 tests/*.sh 以 source 方式加载。$0 是调用脚本，
# 因此用调用脚本所在目录解析仓库根，兼容从仓库根或子目录执行。

_keynux_lib=$(CDPATH= cd -- "$(dirname -- "$0")/../data/boot" && pwd)
. "$_keynux_lib/device-profile.sh"
