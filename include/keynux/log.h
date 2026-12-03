/* 合成器日志：独立文件、时间戳、级别与致命信号回栈。 */
#pragma once

#include <stdbool.h>

#include <wlr/util/log.h>

bool kx_log_init(const char *path);
void kx_log_init_wlr(enum wlr_log_importance verbosity);
void kx_log_shutdown(void);
const char *kx_log_path(void);
void kx_log_message(enum wlr_log_importance importance,
	const char *format, ...)
	__attribute__((format(printf, 2, 3)));
void kx_log_install_crash_handlers(void);
