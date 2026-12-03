# 日志与故障定位

Keynux 同时保留三类记录：会话脚本的启动快照、合成器自身的结构化日志，以及 systemd journal。三者相互独立，任何一类缺失时仍能还原启动过程。

## 日志位置

| 来源 | 路径 | 写入方 |
| --- | --- | --- |
| 会话日志 | `~/.local/state/keynux/session.log` | `keynux-session` |
| 合成器日志 | `~/.local/state/keynux/keynux-wm.log` | `keynux-wm` |
| 系统日志 | `/var/log/journal` | systemd-journald |

`XDG_STATE_HOME` 存在时，前两项位于 `$XDG_STATE_HOME/keynux`；状态目录不可创建时回退到 `~/.keynux`。`KEYNUX_LOG` 可以单独覆盖合成器日志路径。

## 合成器日志

`src/core/log.c` 提供 `kx_log_init`、`kx_log_shutdown` 与 `kx_log_message`。日志行包含本地时间、毫秒、级别与正文，例如：

```text
2026-12-03 15:20:31.482 [INFO] Keynux 合成器启动，版本 0.4.0，PID 412
2026-12-03 15:20:31.495 [INFO] 日志文件：/home/keynux/.local/state/keynux/keynux-wm.log
2026-12-03 15:20:33.117 [ERROR] 提交帧失败：...（每秒最多记录一次）
```

日志同时写入 stderr 与文件，因此 `journalctl -u keynux` 和独立文件都能看到内容。启动时若文件超过 4 MiB，先改名为 `.1` 再新建。文件描述符在打开后复制到 64 以上，避免 libseat 初始化 seatd 时关闭低编号描述符；写入返回 `EBADF` 时自动按原路径重开并重写当前行。重开时先关闭旧描述符，再打开新文件，避免 `F_DUPFD_CLOEXEC` 复用刚释放的高位编号后把新描述符误关。`ERROR` 级日志在写入后执行 `fdatasync`，掉电时保留最后一条错误。

wlroots 自身的日志与合成器日志共用同一条输出通道，默认级别为 `INFO`。需要在现场记录调试信息时，由会话脚本向 `keynux-wm` 传入 `-d`，或在命令行手动运行 `keynux-wm -d`。启动参数中的 `loglevel=7` 只影响内核打印，不改变合成器日志级别。

## 崩溃与卡死

`kx_install_crash_handlers` 接管 `SIGSEGV`、`SIGABRT`、`SIGBUS`、`SIGILL` 与 `SIGFPE`。信号到达时先写入一行“致命信号 N，合成器终止”，再用 `backtrace_symbols_fd` 输出调用栈，最后 `_exit(128 + N)`。构建开启 `export_dynamic`，因此栈中可显示函数名与偏移。

渲染看门狗在独立线程中运行，监测两个事件：主循环 tick 与成功提交的帧。启动后 15 秒内不判定；之后超过 5 秒没有新进展，记录“渲染停滞”并以退出码 70 结束，由 `keynux.service` 的 `Restart=always` 在 3 秒后重启。`KEYNUX_WATCHDOG_TIMEOUT_MS` 可调整阈值，设为 `0` 或负值关闭看门狗。

`kx_watchdog_commit(false)` 不刷新成功时间，因此连续提交失败与主循环卡死走同一条判定路径。提交失败本身按输出限流记录，恢复时记录“帧提交恢复”。

## 会话快照

`keynux-session` 在启动合成器之前写入以下内容：

- 启动时间、内核版本、`/proc/cmdline`；
- 每个 `/sys/class/drm/card*/status` 与连接器名称；
- `dmesg` 最后 120 行；
- 会话期间背光亮度、`bl_power` 与连接器状态的变化，每 2 秒采样一次，仅在值改变时写入。

合成器的退出码由 systemd 记录在 journal 中，`systemctl status keynux` 可直接查看。

`session.log` 超过 1 MiB 时轮转为 `.1`。会话脚本通过 `tee -a` 写入每个段落，避免 shell 对普通文件的块缓冲在 `exec keynux-wm` 时丢失内容。脚本同时执行 `ulimit -c unlimited`，崩溃时由 systemd-coredump 或内核 core 模式保留转储。

## 会话目录的回退

`keynux-session` 的运行时目录默认取 `/run/user/$(id -u)`，由 logind 通过 `pam_systemd` 建立。`keynux.service` 已声明 `After=systemd-logind.service`，正常启动时该目录已经存在。若目录仍未建立或不可写，脚本回退到 `~/.run`，再设置 `XDG_RUNTIME_DIR`，避免会话在合成器启动之前退出。

状态目录默认取 `$XDG_STATE_HOME/keynux` 或 `~/.local/state/keynux`；两级都不可创建时回退到 `~/.keynux`。两条日志路径始终位于同一状态目录，便于一次取出 `session.log` 与 `keynux-wm.log`。

## journal 持久化

`90-keynux.conf` 设置 `Storage=persistent`、`SystemMaxUse=64M`、`SystemMaxFileSize=8M`、`RuntimeMaxUse=16M`、`SyncIntervalSec=1s`。`keynux-tmpfiles.conf` 创建 `/var/log/journal` 并设置 `root:systemd-journal` 属主。这样即使根分区以只读方式挂载过，journal 目录也会在下次启动时恢复。

读取指定启动的日志：

```sh
journalctl --list-boots
journalctl -b -1 -u keynux --no-pager
journalctl -k -b -1 --no-pager | tail -200
```

## 黑屏时的取证顺序

1. 保持设备通电，等待 10 秒，让看门狗完成一次重启判定。
2. 重新挂载启动分区，确认 `extlinux.conf` 中没有 `quiet`，`loglevel=7`。
3. 读取 `keynux-wm.log` 的最后 50 行，确认最后一条是“提交帧失败”“渲染停滞”还是“致命信号”。状态目录不可写时，日志位于 `~/.keynux`。
4. 读取 `session.log`，确认 DRM 连接器在会话启动时是否为 `connected`，并确认脚本记录的运行时目录。
5. 执行 `journalctl -b -1 -u keynux`，对照 systemd 记录的重启次数与退出码。
6. 若日志停在输入法接入之后，先禁用 `ime_command` 对照启动，并检查 `keynux-wm.log` 中的“识别输入法窗口”记录。
7. 若日志停在启动阶段，使用 `journalctl -k -b -1` 检查 panel、DSI、PWM 背光与 `sun4i-drm` 的 probe 顺序。

日志只记录合成器与内核可见的状态。背光被外部工具写成 0、面板供电被 GPIO 拉低、或 U-Boot 选择了错误的内存时序，都不会留下合成器日志，需要结合串口或可调电源确认。
