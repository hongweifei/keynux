# 电源管理

Keynux 的电源管理围绕三类事件组织：电池状态变化、电源键与合盖开关、低电量阈值。桌面层负责呈现与交互，系统动作通过 logind 执行，合成器不直接写 `/sys/power/state`。

## 状态来源

电池、充电器与合盖状态来自内核：

| 对象 | 路径 | 用途 |
| --- | --- | --- |
| 电池 | `/sys/class/power_supply/*/` 中 `type=Battery` | `capacity`、`status`、`energy_now`、`power_now` |
| 外接电源 | `type=Mains/USB/USB_C/...` | `online` 为 1 时视为已接电源 |
| 合盖 | `SW_LID`，经 libinput 上报为 `WLR_INPUT_DEVICE_SWITCH` | 开合状态与自动休眠 |
| 电源键 | `KEY_POWER` | 打开电源菜单或直接休眠 |

`kx_power` 每 5 秒扫描一次 sysfs，状态变化时刷新顶栏；容量、充电状态与预计时间同时写入 IPC 状态。电量无法读取时容量为 -1，顶栏显示 `--%`，不影响其他功能。

```mermaid
flowchart LR
    SYS["sysfs power_supply"] --> POLL["kx_power_poll<br/>每 5 秒"]
    POLL --> STATE["kx_power_status"]
    STATE --> BAR["顶栏电量"]
    STATE --> MENU["电源菜单摘要"]
    STATE --> IPC["keynuxctl state"]
    STATE --> LOW{"低电量阈值"}
    LOW -- "≤ 10%" --> TOAST["提示充电"]
    LOW -- "≤ 3%" --> TIMER["30 秒后关机"]
```

## 顶栏与电源菜单

顶栏在系统状态与时钟之间显示电量：

- 普通放电显示 `82%`。
- 充电或已充满且接着电源显示 `82%+`，颜色为绿色。
- 容量不高于 10% 时显示红色。

`KEY_POWER` 在桌面打开电源菜单。菜单包含休眠、重启、关机三项，顶部给出电池容量、充放电状态、预计时间与外接电源标记。休眠立即执行；重启与关机需要再按一次 `A` 确认，方向键移动会取消确认。`B` 或 `Y` 关闭菜单。

游戏模式下界面层隐藏，`KEY_POWER` 直接休眠，避免在游戏中弹出菜单。该行为可用 `power_key_action = suspend` 改为桌面也直接休眠。

## 合盖

SP 机型的合盖开关上报 `SW_LID`。`seat` 把开关设备交给 `kx_power_add_switch()`，合盖后按 `lid_suspend_delay_ms` 延时进入休眠，开盖取消未执行的延时。延时用于过滤开合瞬间的抖动，默认 1.2 秒。

`lid_action = ignore` 时只记录合盖状态，不触发休眠，适合外接显示器或持续下载的场景。合盖不锁屏，也不结束应用；休眠与恢复由内核与 logind 完成，合成器进程与标签状态保持不变。

## 低电量

放电状态下：

| 阈值 | 行为 |
| --- | --- |
| `low_battery_percent`，默认 10 | 顶栏电量变红，状态栏提示“电量低，请及时充电” |
| `critical_battery_percent`，默认 3 | 提示“电量极低，30 秒后关机”，到期执行关机 |

接入电源或状态转为充电后，两个阈值都会复位，已安排的关机取消。阈值设为 0 可关闭对应处理。关机前合成器先收起屏幕键盘，再提交 `loginctl poweroff`。

## 系统动作与权限

合成器以 `keynux` 用户运行，电源动作统一调用：

| 动作 | 命令 | polkit 动作 |
| --- | --- | --- |
| 休眠 | `loginctl suspend` | `org.freedesktop.login1.suspend` |
| 重启 | `loginctl reboot` | `org.freedesktop.login1.reboot` |
| 关机 | `loginctl poweroff` | `org.freedesktop.login1.power-off` |

`keynux-system` 安装两项系统配置：

- `/etc/systemd/logind.conf.d/10-keynux-logind.conf`：把电源键、休眠键与合盖交给会话处理，避免 logind 抢先挂起。
- `/usr/share/polkit-1/rules.d/50-keynux-power.rules`：允许本地活跃的 `wheel` 用户执行上述三个动作。

这样合成器无需 root，也无需在进程内保存提权凭据。镜像基础包包含 `polkit`；已装系统由 `keynux-system` 的依赖拉取。

## 配置

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `power_key_action` | `menu` | `menu` 打开电源菜单，`suspend` 直接休眠 |
| `lid_action` | `suspend` | `suspend` 合盖休眠，`ignore` 忽略合盖 |
| `lid_suspend_delay_ms` | `1200` | 合盖到休眠的延时，范围 200–10000 |
| `low_battery_percent` | `10` | 低电量提示阈值，0 关闭 |
| `critical_battery_percent` | `3` | 强制关机阈值，0 关闭，且不高于提示阈值 |

配置写入 `/etc/keynux/keynux.conf`，用户覆盖写入 `~/.config/keynux/keynux.conf`。设置中心保存用户配置时会保留这些字段。

## IPC

```sh
keynuxctl state            # power 对象包含 battery、capacity、batteryState、acOnline、lidClosed、secondsLeft
keynuxctl power.open       # 打开电源菜单
keynuxctl power.close
keynuxctl power.toggle
keynuxctl power.suspend
keynuxctl power.reboot
keynuxctl power.off
keynuxctl power.refresh    # 立即重读 sysfs
```

`state` 的 `power` 对象：

```json
{"battery":true,"capacity":82,"batteryState":"discharging","acOnline":false,
 "lidClosed":false,"secondsLeft":-1,"open":false,"focus":0,"count":3,"lastAction":""}
```

`batteryState` 取值为 `charging`、`discharging`、`full`、`idle`、`unknown`。`lastAction` 记录最近一次提交的动作，未执行过为空串。

## 测试

无头冒烟使用 `KEYNUX_POWER_SYSFS` 指向伪造的 `power_supply` 目录，并用 `KEYNUX_POWER_DRY_RUN=1` 阻止真正调用 logind：

```sh
KEYNUX_POWER_SYSFS=/tmp/power KEYNUX_POWER_DRY_RUN=1 \
  XDG_RUNTIME_DIR=/tmp/kx ./build/keynux-wm -H -c /dev/null
```

`tests/smoke.sh` 覆盖电池读取、容量、充放电状态、菜单开关与焦点、休眠动作记录、预览模式不退出、刷新后容量与充电状态更新。真机需要补充：

1. `tests/device-probe.sh` 确认 AXP717 暴露 `capacity`、`status`、`power_now`。
2. 按电源键验证菜单打开，选择休眠后系统进入 suspend，再按电源键恢复。
3. 合盖后按设定延时休眠，开盖恢复；外接电源时按 `lid_action` 行为验证。
4. 放电到阈值附近验证提示与关机，接入电源后验证取消。
