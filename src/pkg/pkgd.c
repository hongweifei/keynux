/* keynux-pkgd：以 root 运行的软件包服务，校验请求并执行 pacman 事务。 */
#include "pkg_protocol.h"
#include "util/buf.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_PACKAGES 16
#define MAX_CATALOG 64

struct package_status {
	char state[16];
	char action[16];
	char message[160];
	char updated[32];
	int packages;
	int upgradable;
	int disk_mb;
	int battery;
	char battery_state[24];
};

struct job {
	pid_t pid;
	char action[16];
	char label[96];
};

static const char *socket_path = KX_PKG_DEFAULT_SOCKET;
static const char *status_path = KX_PKG_DEFAULT_STATUS;
static const char *log_path = KX_PKG_DEFAULT_LOG;
static const char *catalog_path = KX_PKG_DEFAULT_CATALOG;
static const char *pacman_path = "pacman";
static bool allow_unprivileged;
static bool skip_preflight;
static bool running = true;
static struct job current_job;
static struct package_status status = {
	.state = "idle",
	.message = "就绪",
};

static void timestamp(char *out, size_t size) {
	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	strftime(out, size, "%Y-%m-%dT%H:%M:%S", &local);
}

static void ensure_directory(const char *path) {
	char copy[512];
	snprintf(copy, sizeof(copy), "%s", path);
	for (char *cursor = copy + 1; *cursor != '\0'; cursor++) {
		if (*cursor != '/') {
			continue;
		}
		*cursor = '\0';
		mkdir(copy, 0755);
		*cursor = '/';
	}
	mkdir(copy, 0755);
}

static gid_t keynux_group(void) {
	static gid_t cached;
	static bool resolved;
	if (!resolved) {
		struct group *group = getgrnam("keynux");
		cached = group != NULL ? group->gr_gid : (gid_t)-1;
		resolved = true;
	}
	return cached;
}

static void own_group(const char *path) {
	gid_t group = keynux_group();
	if (group != (gid_t)-1 && chown(path, 0, group) < 0) {
		/* 非特权测试环境允许失败；服务以 root 运行时才需要生效。 */
	}
}

static void status_write(void) {
	if (status_path == NULL) {
		return;
	}
	char directory[512];
	snprintf(directory, sizeof(directory), "%s", status_path);
	char *slash = strrchr(directory, '/');
	if (slash != NULL) {
		*slash = '\0';
		ensure_directory(directory);
	}
	char temporary[560];
	snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", status_path,
		(long)getpid());
	FILE *file = fopen(temporary, "w");
	if (file == NULL) {
		return;
	}
	timestamp(status.updated, sizeof(status.updated));
	fprintf(file, "state=%s\n", status.state);
	fprintf(file, "action=%s\n", status.action);
	fprintf(file, "message=%s\n", status.message);
	fprintf(file, "updated=%s\n", status.updated);
	fprintf(file, "packages=%d\n", status.packages);
	fprintf(file, "upgradable=%d\n", status.upgradable);
	fprintf(file, "disk=%d\n", status.disk_mb);
	fprintf(file, "battery=%d\n", status.battery);
	fprintf(file, "batteryState=%s\n", status.battery_state);
	fflush(file);
	fsync(fileno(file));
	fclose(file);
	chmod(temporary, 0644);
	rename(temporary, status_path);
}

static void set_status(const char *state, const char *action,
		const char *message) {
	snprintf(status.state, sizeof(status.state), "%s", state);
	snprintf(status.action, sizeof(status.action), "%s",
		action != NULL ? action : "");
	snprintf(status.message, sizeof(status.message), "%s",
		message != NULL ? message : "");
	status_write();
}

static char *run_capture(const char *const argv[], int *exit_code) {
	int pipe_fds[2];
	if (pipe(pipe_fds) < 0) {
		return NULL;
	}
	pid_t pid = fork();
	if (pid < 0) {
		close(pipe_fds[0]);
		close(pipe_fds[1]);
		return NULL;
	}
	if (pid == 0) {
		close(pipe_fds[0]);
		dup2(pipe_fds[1], STDOUT_FILENO);
		int null = open("/dev/null", O_WRONLY);
		if (null >= 0) {
			dup2(null, STDERR_FILENO);
			close(null);
		}
		close(pipe_fds[1]);
		execvp(argv[0], (char *const *)argv);
		_exit(127);
	}
	close(pipe_fds[1]);
	size_t capacity = 4096;
	size_t length = 0;
	char *output = malloc(capacity);
	if (output == NULL) {
		close(pipe_fds[0]);
		waitpid(pid, NULL, 0);
		return NULL;
	}
	for (;;) {
		if (length + 1 >= capacity) {
			size_t next = capacity * 2;
			char *grown = realloc(output, next);
			if (grown == NULL) {
				free(output);
				close(pipe_fds[0]);
				waitpid(pid, NULL, 0);
				return NULL;
			}
			output = grown;
			capacity = next;
		}
		ssize_t chunk = read(pipe_fds[0], output + length,
			capacity - length - 1);
		if (chunk < 0) {
			if (errno == EINTR) {
				continue;
			}
			break;
		}
		if (chunk == 0) {
			break;
		}
		length += (size_t)chunk;
	}
	close(pipe_fds[0]);
	output[length] = '\0';
	int wait_status = 0;
	while (waitpid(pid, &wait_status, 0) < 0 && errno == EINTR) {
	}
	if (exit_code != NULL) {
		*exit_code = WIFEXITED(wait_status)
			? WEXITSTATUS(wait_status) : 1;
	}
	return output;
}

static char *pacman_capture(const char *first, const char *second,
		const char *third, int *exit_code) {
	const char *argv[6] = {pacman_path, first, second, third, NULL};
	if (third == NULL) {
		argv[3] = NULL;
	}
	if (second == NULL) {
		argv[2] = NULL;
	}
	return run_capture(argv, exit_code);
}

static int installed_version(const char *package, char *out, size_t size) {
	int code = 0;
	char *output = pacman_capture("-Q", "--", package, &code);
	out[0] = '\0';
	if (output == NULL || code != 0) {
		free(output);
		return 0;
	}
	char name[64];
	char version[64];
	if (sscanf(output, "%63s %63s", name, version) == 2 &&
			strcmp(name, package) == 0) {
		snprintf(out, size, "%s", version);
	}
	free(output);
	return out[0] != '\0';
}

static bool package_available(const char *package) {
	int code = 0;
	char *output = pacman_capture("-Si", "--", package, &code);
	free(output);
	return code == 0;
}

static void refresh_counts(void) {
	int code = 0;
	char *output = pacman_capture("-Q", NULL, NULL, &code);
	int packages = 0;
	if (output != NULL && code == 0) {
		for (char *cursor = output; *cursor != '\0'; cursor++) {
			if (*cursor == '\n') {
				packages++;
			}
		}
		if (output[0] != '\0' && output[strlen(output) - 1] != '\n') {
			packages++;
		}
	}
	free(output);
	status.packages = packages;

	output = pacman_capture("-Qu", NULL, NULL, &code);
	int upgradable = 0;
	if (output != NULL && code == 0) {
		for (char *cursor = output; *cursor != '\0'; cursor++) {
			if (*cursor == '\n') {
				upgradable++;
			}
		}
	}
	free(output);
	status.upgradable = upgradable;

	struct statvfs filesystem;
	status.disk_mb = 0;
	if (statvfs("/var", &filesystem) == 0) {
		status.disk_mb = (int)((uint64_t)filesystem.f_bavail *
			filesystem.f_frsize / (1024 * 1024));
	} else if (statvfs("/", &filesystem) == 0) {
		status.disk_mb = (int)((uint64_t)filesystem.f_bavail *
			filesystem.f_frsize / (1024 * 1024));
	}

	status.battery = -1;
	status.battery_state[0] = '\0';
	glob_t batteries;
	if (glob("/sys/class/power_supply/BAT*", 0, NULL, &batteries) == 0) {
		for (size_t i = 0; i < batteries.gl_pathc; i++) {
			char path[512];
			snprintf(path, sizeof(path), "%s/capacity",
				batteries.gl_pathv[i]);
			FILE *file = fopen(path, "r");
			if (file == NULL) {
				continue;
			}
			int capacity = -1;
			if (fscanf(file, "%d", &capacity) == 1) {
				status.battery = capacity;
			}
			fclose(file);
			snprintf(path, sizeof(path), "%s/status",
				batteries.gl_pathv[i]);
			file = fopen(path, "r");
			if (file != NULL) {
				if (fgets(status.battery_state,
						sizeof(status.battery_state), file) == NULL) {
					status.battery_state[0] = '\0';
				}
				kx_pkg_clean_field(status.battery_state);
				fclose(file);
			}
			break;
		}
	}
	globfree(&batteries);
}

static bool preflight(char *error, size_t size) {
	if (skip_preflight) {
		return true;
	}
	if (status.battery >= 0 && status.battery < 20 &&
			strcmp(status.battery_state, "Discharging") == 0) {
		snprintf(error, size, "电量低于 20%%，请接电源后再操作");
		return false;
	}
	if (status.disk_mb > 0 && status.disk_mb < 256) {
		snprintf(error, size, "可用空间低于 256MiB");
		return false;
	}
	return true;
}

static bool protected_package(const char *package) {
	static const char *const names[] = {
		"pacman", "systemd", "seatd", "linux-keynux", "wlroots-0.20",
		"sudo", "polkit",
	};
	if (strncmp(package, "keynux-", 7) == 0) {
		return true;
	}
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (strcmp(package, names[i]) == 0) {
			return true;
		}
	}
	return false;
}

static bool catalog_contains(const char *package) {
	struct kx_pkg_catalog_entry entries[MAX_CATALOG];
	int count = kx_pkg_load_catalog(catalog_path, entries, MAX_CATALOG);
	for (int i = 0; i < count; i++) {
		if (strcmp(entries[i].package, package) == 0) {
			return true;
		}
	}
	return false;
}

static bool package_installed(const char *package) {
	char version[64];
	return installed_version(package, version, sizeof(version)) != 0;
}

static bool list_contains(char names[][64], int count, const char *name) {
	for (int i = 0; i < count; i++) {
		if (strcmp(names[i], name) == 0) {
			return true;
		}
	}
	return false;
}

static void list_add(char names[][64], int *count, const char *name) {
	if (list_contains(names, *count, name)) {
		return;
	}
	snprintf(names[*count], 64, "%s", name);
	(*count)++;
}

static void append_log_header(const char *action, char *const argv[]) {
	int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd < 0) {
		return;
	}
	char now[32];
	timestamp(now, sizeof(now));
	dprintf(fd, "\n[%s] %s:", now, action);
	for (int i = 0; argv[i] != NULL; i++) {
		dprintf(fd, " %s", argv[i]);
	}
	dprintf(fd, "\n");
	fsync(fd);
	close(fd);
}

static bool start_job(const char *action, const char *label,
		char *const argv[]) {
	if (current_job.pid > 0) {
		return false;
	}
	append_log_header(action, argv);
	int log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (log_fd < 0) {
		return false;
	}
	pid_t pid = fork();
	if (pid < 0) {
		close(log_fd);
		return false;
	}
	if (pid == 0) {
		setpgid(0, 0);
		dup2(log_fd, STDOUT_FILENO);
		dup2(log_fd, STDERR_FILENO);
		close(log_fd);
		execvp(argv[0], argv);
		_exit(127);
	}
	close(log_fd);
	current_job.pid = pid;
	snprintf(current_job.action, sizeof(current_job.action), "%s", action);
	snprintf(current_job.label, sizeof(current_job.label), "%s", label);
	set_status("running", action, label);
	return true;
}

static void wait_job(void) {
	if (current_job.pid <= 0) {
		return;
	}
	int wait_status = 0;
	pid_t result = waitpid(current_job.pid, &wait_status, WNOHANG);
	if (result == 0) {
		return;
	}
	if (result < 0 && errno == EINTR) {
		return;
	}
	bool success = result == current_job.pid && WIFEXITED(wait_status) &&
		WEXITSTATUS(wait_status) == 0;
	char message[160];
	if (success) {
		snprintf(message, sizeof(message), "%s完成",
			current_job.action);
	} else {
		snprintf(message, sizeof(message), "%s失败，请查看日志",
			current_job.action);
	}
	current_job.pid = 0;
	refresh_counts();
	set_status(success ? "idle" : "failed", current_job.action, message);
}

static void send_all(int fd, const char *data, size_t length) {
	size_t written = 0;
	while (written < length) {
		ssize_t chunk = write(fd, data + written, length - written);
		if (chunk < 0) {
			if (errno == EINTR) {
				continue;
			}
			return;
		}
		if (chunk == 0) {
			return;
		}
		written += (size_t)chunk;
	}
}

static void send_ok(int fd, struct kx_buf *payload) {
	send_all(fd, "OK\n", 3);
	if (payload != NULL && payload->data != NULL) {
		send_all(fd, payload->data, payload->length);
	}
	send_all(fd, "END\n", 4);
}

static void send_error(int fd, const char *message) {
	char line[256];
	char clean[200];
	snprintf(clean, sizeof(clean), "%s", message);
	kx_pkg_clean_field(clean);
	int length = snprintf(line, sizeof(line), "ERR\t%s\n", clean);
	if (length > 0) {
		send_all(fd, line, (size_t)length);
	}
}

static int installed_apps(struct kx_buf *payload) {
	struct kx_pkg_catalog_entry entries[MAX_CATALOG];
	int count = kx_pkg_load_catalog(catalog_path, entries, MAX_CATALOG);
	int emitted = 0;
	for (int i = 0; i < count; i++) {
		char version[64];
		int installed = installed_version(entries[i].package, version,
			sizeof(version));
		if (!kx_buf_addf(payload, "%s\t%s\t%s\t%s\t%d\t%s\t%s\t%s\n",
				entries[i].id, entries[i].name, entries[i].package,
				version, installed, entries[i].comment,
				entries[i].category, entries[i].requires)) {
			break;
		}
		emitted++;
	}
	return emitted;
}

static int search_packages(const char *query, struct kx_buf *payload) {
	const char *argv[] = {pacman_path, "-Ss", "--", query, NULL};
	int code = 0;
	char *output = run_capture(argv, &code);
	if (output == NULL || code != 0) {
		free(output);
		return -1;
	}
	int emitted = 0;
	char *save_line = NULL;
	char *line = strtok_r(output, "\n", &save_line);
	char repo[32] = "";
	char name[64] = "";
	char version[64] = "";
	bool installed = false;
	while (line != NULL && emitted < 40) {
		if (line[0] != ' ' && line[0] != '\t') {
			repo[0] = name[0] = version[0] = '\0';
			installed = strstr(line, "[installed]") != NULL;
			char *space = strchr(line, ' ');
			if (space != NULL) {
				*space = '\0';
				char *slash = strchr(line, '/');
				if (slash != NULL) {
					snprintf(repo, sizeof(repo), "%.*s",
						(int)(slash - line), line);
					snprintf(name, sizeof(name), "%s", slash + 1);
				}
				char *rest = space + 1;
				while (*rest == ' ') rest++;
				char *end = strpbrk(rest, " \t");
				if (end != NULL) *end = '\0';
				snprintf(version, sizeof(version), "%s", rest);
			}
		} else if (name[0] != '\0') {
			const char *comment = line;
			while (*comment == ' ' || *comment == '\t') comment++;
			kx_buf_addf(payload, "%s\t%s\t%s\t%d\t%s\n", repo,
				name, version, installed, comment);
			emitted++;
			name[0] = '\0';
		}
		line = strtok_r(NULL, "\n", &save_line);
	}
	free(output);
	return emitted;
}

static int installed_packages(struct kx_buf *payload) {
	int code = 0;
	char *output = pacman_capture("-Q", NULL, NULL, &code);
	if (output == NULL || code != 0) {
		free(output);
		return -1;
	}
	int count = 0;
	char *save = NULL;
	char *line = strtok_r(output, "\n", &save);
	while (line != NULL) {
		char name[64];
		char version[64];
		if (sscanf(line, "%63s %63s", name, version) == 2) {
			kx_buf_addf(payload, "%s\t%s\n", name, version);
			count++;
		}
		line = strtok_r(NULL, "\n", &save);
	}
	free(output);
	return count;
}

static int tail_log(struct kx_buf *payload) {
	FILE *file = fopen(log_path, "r");
	if (file == NULL) {
		return 0;
	}
	if (fseek(file, 0, SEEK_END) != 0) {
		fclose(file);
		return 0;
	}
	long size = ftell(file);
	long start = size > 12000 ? size - 12000 : 0;
	fseek(file, start, SEEK_SET);
	char line[512];
	int lines = 0;
	char saved[32][512];
	while (fgets(line, sizeof(line), file) != NULL) {
		kx_pkg_clean_field(line);
		snprintf(saved[lines % 32], sizeof(saved[0]), "%s", line);
		lines++;
	}
	fclose(file);
	int count = lines < 32 ? lines : 32;
	int first = lines > 32 ? lines - 32 : 0;
	for (int i = 0; i < count; i++) {
		kx_buf_addf(payload, "%s\n",
			saved[(first + i) % 32]);
	}
	return count;
}

static void status_payload(struct kx_buf *payload) {
	status_write();
	kx_buf_addf(payload, "state=%s\n", status.state);
	kx_buf_addf(payload, "action=%s\n", status.action);
	kx_buf_addf(payload, "message=%s\n", status.message);
	kx_buf_addf(payload, "updated=%s\n", status.updated);
	kx_buf_addf(payload, "packages=%d\n", status.packages);
	kx_buf_addf(payload, "upgradable=%d\n", status.upgradable);
	kx_buf_addf(payload, "disk=%d\n", status.disk_mb);
	kx_buf_addf(payload, "battery=%d\n", status.battery);
	kx_buf_addf(payload, "batteryState=%s\n", status.battery_state);
}

static int split_fields(char *request, char *fields[], int capacity) {
	int count = 0;
	char *save = NULL;
	char *field = strtok_r(request, "\t", &save);
	while (field != NULL && count < capacity) {
		fields[count++] = field;
		field = strtok_r(NULL, "\t", &save);
	}
	return count;
}

static void dispatch(int fd, char *request) {
	char *fields[KX_PKG_MAX_FIELDS] = {0};
	int count = split_fields(request, fields, KX_PKG_MAX_FIELDS);
	if (count == 0) {
		send_error(fd, "空请求");
		return;
	}
	const char *command = fields[0];
	struct kx_buf payload = {0};

	if (strcmp(command, "STATUS") == 0) {
		status_payload(&payload);
		send_ok(fd, &payload);
	} else if (strcmp(command, "APPS") == 0) {
		if (installed_apps(&payload) < 0) {
			send_error(fd, "读取应用清单失败");
		} else {
			send_ok(fd, &payload);
		}
	} else if (strcmp(command, "INSTALLED") == 0) {
		if (installed_packages(&payload) < 0) {
			send_error(fd, "读取软件包列表失败");
		} else {
			send_ok(fd, &payload);
		}
	} else if (strcmp(command, "SEARCH") == 0) {
		if (count < 2 || fields[1][0] == '\0') {
			send_error(fd, "search 需要关键词");
		} else {
			int found = search_packages(fields[1], &payload);
			if (found < 0) {
				send_error(fd, "软件仓库不可用，请先刷新");
			} else {
				send_ok(fd, &payload);
			}
		}
	} else if (strcmp(command, "LOG") == 0) {
		tail_log(&payload);
		send_ok(fd, &payload);
	} else if (strcmp(command, "INSTALL") == 0 ||
			strcmp(command, "REMOVE") == 0) {
		bool remove = strcmp(command, "REMOVE") == 0;
		if (count < 2) {
			send_error(fd, remove ? "remove 需要包名" :
				"install 需要包名");
			goto done;
		}
		if (current_job.pid > 0) {
			send_error(fd, "已有软件包任务正在运行");
			goto done;
		}
		if (count - 1 > MAX_PACKAGES) {
			send_error(fd, "一次最多处理 16 个软件包");
			goto done;
		}
		char *argv[6 + MAX_PACKAGES] = {0};
		int argument = 0;
		argv[argument++] = (char *)pacman_path;
		argv[argument++] = remove ? "-Rns" : "-Sy";
		argv[argument++] = remove ? "--noconfirm" : "--needed";
		argv[argument++] = remove ? "--noprogressbar" : "--noconfirm";
		if (!remove) {
			argv[argument++] = "--noprogressbar";
		}
		int packages = 0;
		for (int i = 1; i < count && packages < MAX_PACKAGES; i++) {
			if (!kx_pkg_name_valid(fields[i])) {
				send_error(fd, "包名不合法");
				goto done;
			}
			if (protected_package(fields[i])) {
				send_error(fd, "核心软件包由系统更新维护");
				goto done;
			}
			if (remove && !catalog_contains(fields[i])) {
				send_error(fd, "该软件包不在应用清单中，不能卸载");
				goto done;
			}
			if (!remove && !package_available(fields[i])) {
				send_error(fd, "软件仓库中没有该包，请先刷新");
				goto done;
			}
			argv[argument++] = fields[i];
			packages++;
		}
		if (packages == 0) {
			send_error(fd, "没有可操作的包");
			goto done;
		}
		char error[160];
		if (!preflight(error, sizeof(error))) {
			send_error(fd, error);
			goto done;
		}
		char label[160];
		snprintf(label, sizeof(label), "%s %s",
			remove ? "正在卸载" : "正在安装", fields[1]);
		if (!start_job(remove ? "卸载" : "安装", label, argv)) {
			send_error(fd, "无法启动 pacman");
			goto done;
		}
		kx_buf_addf(&payload, "%s\n", label);
		send_ok(fd, &payload);
	} else if (strcmp(command, "UPGRADE") == 0) {
		if (current_job.pid > 0) {
			send_error(fd, "已有软件包任务正在运行");
			goto done;
		}
		if (count - 1 > MAX_PACKAGES) {
			send_error(fd, "一次最多处理 16 个软件包");
			goto done;
		}
		char names[MAX_PACKAGES][64];
		int packages = 0;
		if (count > 1) {
			for (int i = 1; i < count; i++) {
				if (!kx_pkg_name_valid(fields[i])) {
					send_error(fd, "包名不合法");
					goto done;
				}
				if (protected_package(fields[i])) {
					send_error(fd, "核心软件包由系统更新维护");
					goto done;
				}
				if (!catalog_contains(fields[i])) {
					send_error(fd, "该软件包不在应用清单中，不能更新");
					goto done;
				}
				if (!package_installed(fields[i])) {
					send_error(fd, "该软件包尚未安装");
					goto done;
				}
				list_add(names, &packages, fields[i]);
			}
		} else {
			struct kx_pkg_catalog_entry entries[MAX_CATALOG];
			int catalog = kx_pkg_load_catalog(catalog_path, entries,
				MAX_CATALOG);
			for (int i = 0; i < catalog; i++) {
				if (packages >= MAX_PACKAGES) {
					send_error(fd, "已安装的可选功能超过 16 个，请指定包名更新");
					goto done;
				}
				if (protected_package(entries[i].package)) {
					continue;
				}
				if (!package_installed(entries[i].package)) {
					continue;
				}
				list_add(names, &packages, entries[i].package);
			}
		}
		if (packages == 0) {
			send_error(fd, "没有已安装的可选功能");
			goto done;
		}
		char *argv[6 + MAX_PACKAGES] = {0};
		int argument = 0;
		argv[argument++] = (char *)pacman_path;
		argv[argument++] = "-Sy";
		argv[argument++] = "--needed";
		argv[argument++] = "--noconfirm";
		argv[argument++] = "--noprogressbar";
		for (int i = 0; i < packages; i++) {
			argv[argument++] = names[i];
		}
		char error[160];
		if (!preflight(error, sizeof(error))) {
			send_error(fd, error);
			goto done;
		}
		char label[160];
		snprintf(label, sizeof(label), "正在更新 %d 个可选功能", packages);
		if (!start_job("更新", label, argv)) {
			send_error(fd, "无法启动 pacman");
			goto done;
		}
		kx_buf_addf(&payload, "%s\n", label);
		send_ok(fd, &payload);
	} else if (strcmp(command, "SYNC") == 0) {
		if (current_job.pid > 0) {
			send_error(fd, "已有软件包任务正在运行");
			goto done;
		}
		char *argv[] = {(char *)pacman_path, "-Sy", "--noconfirm",
			"--noprogressbar", NULL};
		if (!start_job("刷新", "正在刷新软件仓库", argv)) {
			send_error(fd, "无法启动 pacman");
			goto done;
		}
		kx_buf_addf(&payload, "正在刷新软件仓库\n");
		send_ok(fd, &payload);
	} else {
		send_error(fd, "未知命令");
	}
done:
	kx_buf_free(&payload);
}

static void handle_client(int fd) {
	struct timeval timeout = {.tv_sec = 3, .tv_usec = 0};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	char request[4096];
	size_t length = 0;
	while (length + 1 < sizeof(request)) {
		ssize_t chunk = read(fd, request + length,
			sizeof(request) - length - 1);
		if (chunk < 0) {
			if (errno == EINTR) {
				continue;
			}
			close(fd);
			return;
		}
		if (chunk == 0) {
			break;
		}
		length += (size_t)chunk;
		if (memchr(request, '\n', length) != NULL) {
			break;
		}
	}
	request[length] = '\0';
	char *newline = strchr(request, '\n');
	if (newline != NULL) {
		*newline = '\0';
	}
	if (request[0] == '\0') {
		send_error(fd, "空请求");
		close(fd);
		return;
	}
	dispatch(fd, request);
	close(fd);
}

static int create_listener(void) {
	char directory[512];
	snprintf(directory, sizeof(directory), "%s", socket_path);
	char *slash = strrchr(directory, '/');
	if (slash != NULL) {
		*slash = '\0';
		ensure_directory(directory);
		chmod(directory, 0750);
		own_group(directory);
	}
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0) {
		return -1;
	}
	struct sockaddr_un address = {0};
	address.sun_family = AF_UNIX;
	if (strlen(socket_path) >= sizeof(address.sun_path)) {
		close(fd);
		errno = ENAMETOOLONG;
		return -1;
	}
	snprintf(address.sun_path, sizeof(address.sun_path), "%s", socket_path);
	unlink(socket_path);
	if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
		int saved = errno;
		close(fd);
		errno = saved;
		return -1;
	}
	chmod(socket_path, 0660);
	own_group(socket_path);
	if (listen(fd, 8) < 0) {
		int saved = errno;
		close(fd);
		errno = saved;
		return -1;
	}
	return fd;
}

static void handle_signal(int signal_number) {
	(void)signal_number;
	running = false;
}

static void usage(void) {
	printf("用法：keynux-pkgd [选项]\n"
		"  --socket PATH          控制套接字，默认 %s\n"
		"  --status PATH          状态文件，默认 %s\n"
		"  --log PATH             日志文件，默认 %s\n"
		"  --catalog DIR          应用清单目录，默认 %s\n"
		"  --pacman PATH          pacman 可执行文件\n"
		"  --allow-unprivileged   允许非 root 运行，仅用于测试\n"
		"  --skip-preflight       跳过电量与空间检查，仅用于测试\n",
		KX_PKG_DEFAULT_SOCKET, KX_PKG_DEFAULT_STATUS,
		KX_PKG_DEFAULT_LOG, KX_PKG_DEFAULT_CATALOG);
}

static void parse_args(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
			socket_path = argv[++i];
		} else if (strcmp(argv[i], "--status") == 0 && i + 1 < argc) {
			status_path = argv[++i];
		} else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
			log_path = argv[++i];
		} else if (strcmp(argv[i], "--catalog") == 0 && i + 1 < argc) {
			catalog_path = argv[++i];
		} else if (strcmp(argv[i], "--pacman") == 0 && i + 1 < argc) {
			pacman_path = argv[++i];
		} else if (strcmp(argv[i], "--allow-unprivileged") == 0) {
			allow_unprivileged = true;
		} else if (strcmp(argv[i], "--skip-preflight") == 0) {
			skip_preflight = true;
		} else if (strcmp(argv[i], "--help") == 0 ||
				strcmp(argv[i], "-h") == 0) {
			usage();
			exit(0);
		} else {
			fprintf(stderr, "未知选项：%s\n", argv[i]);
			exit(2);
		}
	}
}

int main(int argc, char **argv) {
	parse_args(argc, argv);
	if (geteuid() != 0 && !allow_unprivileged) {
		fprintf(stderr, "错误：软件包服务需要 root 权限\n");
		return 1;
	}
	signal(SIGPIPE, SIG_IGN);
	signal(SIGTERM, handle_signal);
	signal(SIGINT, handle_signal);

	char directory[512];
	snprintf(directory, sizeof(directory), "%s", log_path);
	char *slash = strrchr(directory, '/');
	if (slash != NULL) {
		*slash = '\0';
		ensure_directory(directory);
	}
	refresh_counts();
	status_write();

	int listener = create_listener();
	if (listener < 0) {
		fprintf(stderr, "错误：无法创建控制套接字 %s：%s\n",
			socket_path, strerror(errno));
		return 1;
	}
	fprintf(stderr, "keynux-pkgd 已启动：%s\n", socket_path);

	struct pollfd poll_fd = {.fd = listener, .events = POLLIN};
	while (running) {
		int ready = poll(&poll_fd, 1, 200);
		if (ready < 0 && errno != EINTR) {
			break;
		}
		if (ready > 0 && (poll_fd.revents & POLLIN)) {
			int client = accept4(listener, NULL, NULL, SOCK_CLOEXEC);
			if (client >= 0) {
				handle_client(client);
			}
		}
		wait_job();
	}
	if (current_job.pid > 0) {
		kill(-current_job.pid, SIGTERM);
	}
	close(listener);
	unlink(socket_path);
	return 0;
}
