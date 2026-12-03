#include "keynux/watchdog.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "keynux/log.h"

static pthread_t watchdog_thread;
static atomic_bool watchdog_running;
static atomic_bool frame_seen;
static atomic_ullong last_tick_ms;
static atomic_ullong last_frame_ms;
static atomic_ullong started_ms;
static int watchdog_timeout_ms;

static uint64_t monotonic_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static void watchdog_fail(const char *reason) {
	kx_log_message(WLR_ERROR, "看门狗触发：%s，退出合成器等待重启", reason);
	_exit(70);
}

static void *watchdog_main(void *data) {
	(void)data;
	while (atomic_load(&watchdog_running)) {
		sleep(1);
		if (!atomic_load(&watchdog_running)) {
			break;
		}
		uint64_t now = monotonic_ms();
		uint64_t started = atomic_load(&started_ms);
		if (now - started < 15000) {
			continue;
		}
		uint64_t tick = atomic_load(&last_tick_ms);
		if (tick != 0 && now - tick > (uint64_t)watchdog_timeout_ms) {
			watchdog_fail("主循环超过阈值没有推进");
		}
		bool seen = atomic_load(&frame_seen);
		uint64_t frame = atomic_load(&last_frame_ms);
		if (!seen && now - started > (uint64_t)watchdog_timeout_ms + 15000) {
			watchdog_fail("启动后没有成功提交帧");
		}
		if (seen && frame != 0 &&
				now - frame > (uint64_t)watchdog_timeout_ms) {
			watchdog_fail("帧提交超过阈值没有成功");
		}
	}
	return NULL;
}

bool kx_watchdog_start(void) {
	const char *configured = getenv("KEYNUX_WATCHDOG_TIMEOUT_MS");
	int timeout = 5000;
	if (configured != NULL && *configured != '\0') {
		timeout = atoi(configured);
	}
	if (timeout <= 0) {
		kx_log_message(WLR_INFO, "看门狗已禁用");
		return false;
	}
	if (timeout < 2000) {
		timeout = 2000;
	}
	if (timeout > 60000) {
		timeout = 60000;
	}
	watchdog_timeout_ms = timeout;
	uint64_t now = monotonic_ms();
	atomic_store(&started_ms, now);
	atomic_store(&last_tick_ms, now);
	atomic_store(&last_frame_ms, 0);
	atomic_store(&frame_seen, false);
	atomic_store(&watchdog_running, true);
	if (pthread_create(&watchdog_thread, NULL, watchdog_main, NULL) != 0) {
		atomic_store(&watchdog_running, false);
		kx_log_message(WLR_ERROR, "看门狗线程创建失败");
		return false;
	}
	pthread_detach(watchdog_thread);
	kx_log_message(WLR_INFO, "看门狗已启动，阈值 %d ms", timeout);
	return true;
}

void kx_watchdog_stop(void) {
	atomic_store(&watchdog_running, false);
}

void kx_watchdog_tick(void) {
	atomic_store(&last_tick_ms, monotonic_ms());
}

void kx_watchdog_commit(bool success) {
	if (success) {
		atomic_store(&frame_seen, true);
		atomic_store(&last_frame_ms, monotonic_ms());
	}
}
