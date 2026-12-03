#include "keynux/log.h"

#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define KX_LOG_LIMIT (4 * 1024 * 1024)
#define KX_LOG_LINE 4096

static int log_fd = -1;
static char log_path[512];
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

static const char *importance_name(enum wlr_log_importance importance) {
	switch (importance) {
	case WLR_SILENT:
		return "SILENT";
	case WLR_ERROR:
		return "ERROR";
	case WLR_INFO:
		return "INFO";
	case WLR_DEBUG:
		return "DEBUG";
	default:
		return "LOG";
	}
}

static void make_parent_dirs(const char *path) {
	char buffer[512];
	size_t length = strlen(path);
	if (length == 0 || length >= sizeof(buffer)) {
		return;
	}
	memcpy(buffer, path, length + 1);
	for (char *cursor = buffer + 1; *cursor != '\0'; cursor++) {
		if (*cursor != '/') {
			continue;
		}
		*cursor = '\0';
		if (mkdir(buffer, 0700) != 0 && errno != EEXIST) {
			/* 目录创建失败时保留原路径，open 会给出明确错误。 */
		}
		*cursor = '/';
	}
}

static bool choose_path(char *out, size_t size) {
	const char *explicit_path = getenv("KEYNUX_LOG");
	if (explicit_path != NULL && *explicit_path != '\0') {
		snprintf(out, size, "%s", explicit_path);
		return true;
	}
	const char *state = getenv("XDG_STATE_HOME");
	if (state != NULL && *state != '\0') {
		snprintf(out, size, "%s/keynux/keynux-wm.log", state);
		return true;
	}
	const char *home = getenv("HOME");
	if (home != NULL && *home != '\0') {
		snprintf(out, size, "%s/.local/state/keynux/keynux-wm.log", home);
		return true;
	}
	snprintf(out, size, "/tmp/keynux-wm.log");
	return true;
}

static void rotate_if_needed(const char *path) {
	struct stat info;
	if (stat(path, &info) != 0 || info.st_size < KX_LOG_LIMIT) {
		return;
	}
	char old_path[544];
	snprintf(old_path, sizeof(old_path), "%s.1", path);
	rename(path, old_path);
}

static void write_all(int fd, const char *text, size_t length) {
	while (length > 0) {
		ssize_t written = write(fd, text, length);
		if (written < 0) {
			if (errno == EINTR) {
				continue;
			}
			return;
		}
		text += written;
		length -= (size_t)written;
	}
}

static void log_line(enum wlr_log_importance importance,
		const char *format, va_list args) {
	char message[KX_LOG_LINE];
	vsnprintf(message, sizeof(message), format, args);
	size_t message_length = strlen(message);
	while (message_length > 0 &&
			(message[message_length - 1] == '\n' ||
			 message[message_length - 1] == '\r')) {
		message[--message_length] = '\0';
	}

	struct timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	struct tm local;
	localtime_r(&now.tv_sec, &local);
	char line[KX_LOG_LINE + 128];
	int length = snprintf(line, sizeof(line),
		"%04d-%02d-%02d %02d:%02d:%02d.%03ld [%s] %s\n",
		local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
		local.tm_hour, local.tm_min, local.tm_sec,
		now.tv_nsec / 1000000, importance_name(importance), message);
	if (length <= 0) {
		return;
	}
	if ((size_t)length >= sizeof(line)) {
		length = (int)sizeof(line) - 1;
		line[length - 1] = '\n';
	}

	pthread_mutex_lock(&log_mutex);
	if (log_fd >= 0) {
		write_all(log_fd, line, (size_t)length);
		if (importance <= WLR_ERROR) {
			fdatasync(log_fd);
		}
	}
	write_all(STDERR_FILENO, line, (size_t)length);
	pthread_mutex_unlock(&log_mutex);
}

void kx_log_message(enum wlr_log_importance importance,
		const char *format, ...) {
	va_list args;
	va_start(args, format);
	log_line(importance, format, args);
	va_end(args);
}

static void wlr_log_callback(enum wlr_log_importance importance,
		const char *format, va_list args) {
	log_line(importance, format, args);
}

static void crash_handler(int signal_number) {
	char line[128];
	int length = snprintf(line, sizeof(line),
		"\n*** 致命信号 %d，合成器终止 ***\n", signal_number);
	if (length > 0) {
		write_all(STDERR_FILENO, line, (size_t)length);
	}
	if (log_fd >= 0 && length > 0) {
		write_all(log_fd, line, (size_t)length);
	}
	void *frames[64];
	int count = backtrace(frames, 64);
	if (log_fd >= 0) {
		backtrace_symbols_fd(frames, count, log_fd);
	}
	backtrace_symbols_fd(frames, count, STDERR_FILENO);
	_exit(128 + signal_number);
}

bool kx_log_init(const char *path) {
	if (log_fd >= 0) {
		return true;
	}
	if (path == NULL || *path == '\0') {
		if (!choose_path(log_path, sizeof(log_path))) {
			return false;
		}
	} else {
		snprintf(log_path, sizeof(log_path), "%s", path);
	}
	make_parent_dirs(log_path);
	rotate_if_needed(log_path);
	log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	if (log_fd < 0) {
		snprintf(log_path, sizeof(log_path), "/tmp/keynux-wm.log");
		log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
			0644);
	}
	if (log_fd < 0) {
		log_path[0] = '\0';
		return false;
	}
	return true;
}

void kx_log_shutdown(void) {
	pthread_mutex_lock(&log_mutex);
	if (log_fd >= 0) {
		close(log_fd);
		log_fd = -1;
	}
	pthread_mutex_unlock(&log_mutex);
}

const char *kx_log_path(void) {
	return log_path;
}

void kx_log_install_crash_handlers(void) {
	static const int signals[] = {
		SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE,
	};
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = crash_handler;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESETHAND;
	for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++) {
		sigaction(signals[i], &action, NULL);
	}
}

void kx_log_init_wlr(enum wlr_log_importance verbosity) {
	wlr_log_init(verbosity, wlr_log_callback);
}
