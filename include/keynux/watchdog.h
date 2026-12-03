/* 渲染看门狗：主循环或帧提交长时间无进展时退出，由 systemd 重启会话。 */
#pragma once

#include <stdbool.h>

bool kx_watchdog_start(void);
void kx_watchdog_stop(void);
void kx_watchdog_tick(void);
void kx_watchdog_commit(bool success);
