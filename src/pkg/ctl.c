/* keynux-pkg：软件包服务的命令行客户端。 */
#include "pkg_protocol.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char *socket_path = KX_PKG_DEFAULT_SOCKET;
static bool plain;
static bool no_wait;

static void usage(void) {
	printf("用法：keynux-pkg [--socket PATH] [--plain] [--no-wait] <命令>\n"
		"\n命令：\n"
		"  status                 查看服务与系统状态\n"
		"  apps                   列出应用清单与安装状态\n"
		"  installed              列出已安装软件包\n"
		"  search <关键词>        搜索软件仓库\n"
		"  install <包名...>      安装软件包\n"
		"  remove <包名...>       卸载应用清单中的软件包\n"
		"  upgrade [包名...]      更新已安装的可选功能\n"
		"  refresh                刷新软件仓库索引\n"
		"  log                    查看最近操作日志\n"
		"\n选项：\n"
		"  --plain                输出制表符分隔的原始结果\n"
		"  --no-wait              只提交任务，不等待完成\n"
		"  --socket PATH          指定控制套接字\n");
}

static char *request_or_die(const char *request) {
	char *response = kx_pkg_request(socket_path, request);
	if (response == NULL) {
		fprintf(stderr, "错误：无法连接软件包服务 %s：%s\n",
			socket_path, strerror(errno));
		fprintf(stderr, "请确认 keynux-pkgd 正在运行。\n");
		return NULL;
	}
	if (strncmp(response, "ERR\t", 4) == 0) {
		char *message = response + 4;
		char *newline = strchr(message, '\n');
		if (newline != NULL) {
			*newline = '\0';
		}
		fprintf(stderr, "错误：%s\n", message);
		free(response);
		return NULL;
	}
	if (strncmp(response, "OK\n", 3) != 0) {
		fprintf(stderr, "错误：软件包服务返回了无法识别的响应\n");
		free(response);
		return NULL;
	}
	return response;
}

static char *payload_start(char *response) {
	char *start = strchr(response, '\n');
	return start != NULL ? start + 1 : response + strlen(response);
}

static void strip_end(char *payload) {
	char *end = strstr(payload, "END\n");
	if (end != NULL) {
		*end = '\0';
	}
}

static char *find_value(char *payload, const char *key, char *out,
		size_t size) {
	char pattern[64];
	snprintf(pattern, sizeof(pattern), "%s=", key);
	char *line = payload;
	while (line != NULL && *line != '\0') {
		char *next = strchr(line, '\n');
		if (next != NULL) {
			*next = '\0';
		}
		if (strncmp(line, pattern, strlen(pattern)) == 0) {
			snprintf(out, size, "%s", line + strlen(pattern));
			if (next != NULL) {
				*next = '\n';
			}
			return out;
		}
		if (next == NULL) {
			break;
		}
		*next = '\n';
		line = next + 1;
	}
	out[0] = '\0';
	return NULL;
}

static int print_status(char *payload, bool raw) {
	if (raw) {
		fputs(payload, stdout);
		return 0;
	}
	char value[160];
	struct {
		const char *key;
		const char *label;
	} fields[] = {
		{"state", "状态"},
		{"action", "操作"},
		{"message", "信息"},
		{"updated", "更新时间"},
		{"packages", "已安装包"},
		{"upgradable", "可升级包"},
		{"disk", "可用空间 MiB"},
		{"battery", "电量"},
		{"batteryState", "电池状态"},
	};
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		if (find_value(payload, fields[i].key, value, sizeof(value)) != NULL) {
			if (strcmp(fields[i].key, "state") == 0) {
				const char *text = strcmp(value, "running") == 0
					? "运行中" : (strcmp(value, "failed") == 0
						? "失败" : "空闲");
				printf("%s：%s\n", fields[i].label, text);
			} else if (strcmp(fields[i].key, "battery") == 0 &&
					atoi(value) < 0) {
				printf("%s：无电池\n", fields[i].label);
			} else {
				printf("%s：%s\n", fields[i].label, value);
			}
		}
	}
	return 0;
}

static int print_apps(char *payload, bool raw) {
	if (raw) {
		fputs(payload, stdout);
		return 0;
	}
	printf("%-22s %-18s %s\n", "应用", "软件包", "状态");
	printf("%-22s %-18s %s\n", "----", "------", "----");
	char *line_save = NULL;
	char *line = strtok_r(payload, "\n", &line_save);
	while (line != NULL) {
		if (*line == '\0') {
			line = strtok_r(NULL, "\n", &line_save);
			continue;
		}
		char *fields[8] = {0};
		int count = 0;
		char *cursor = line;
		while (count < 8) {
			fields[count++] = cursor;
			char *tab = strchr(cursor, '\t');
			if (tab == NULL) {
				break;
			}
			*tab = '\0';
			cursor = tab + 1;
		}
		if (count >= 6) {
			printf("%-22s %-18s %s\n", fields[1], fields[2],
				atoi(fields[4]) ? fields[3] : "未安装");
		}
		line = strtok_r(NULL, "\n", &line_save);
	}
	return 0;
}

static int print_installed(char *payload, bool raw) {
	if (raw) {
		fputs(payload, stdout);
		return 0;
	}
	printf("%-24s %s\n", "软件包", "版本");
	char *save = NULL;
	char *line = strtok_r(payload, "\n", &save);
	while (line != NULL) {
		if (*line == '\0') {
			line = strtok_r(NULL, "\n", &save);
			continue;
		}
		char *space = strchr(line, '\t');
		if (space != NULL) {
			*space = '\0';
			printf("%-24s %s\n", line, space + 1);
		}
		line = strtok_r(NULL, "\n", &save);
	}
	return 0;
}

static int print_search(char *payload, bool raw) {
	if (raw) {
		fputs(payload, stdout);
		return 0;
	}
	printf("%-28s %-12s %-10s %s\n", "软件包", "仓库", "版本",
		"说明");
	char *line_save = NULL;
	char *line = strtok_r(payload, "\n", &line_save);
	while (line != NULL) {
		if (*line == '\0') {
			line = strtok_r(NULL, "\n", &line_save);
			continue;
		}
		char *fields[6] = {0};
		int count = 0;
		char *cursor = line;
		while (count < 6) {
			fields[count++] = cursor;
			char *tab = strchr(cursor, '\t');
			if (tab == NULL) {
				break;
			}
			*tab = '\0';
			cursor = tab + 1;
		}
		if (count >= 5) {
			printf("%-28s %-12s %-10s %s\n", fields[1], fields[0],
				fields[2], fields[4]);
		}
		line = strtok_r(NULL, "\n", &line_save);
	}
	return 0;
}

static int wait_for_job(void) {
	char value[160];
	for (int attempt = 0; attempt < 1200; attempt++) {
		char *response = kx_pkg_request(socket_path, "STATUS");
		if (response == NULL) {
			fprintf(stderr, "错误：等待任务时失去服务连接\n");
			return 1;
		}
		char *payload = payload_start(response);
		strip_end(payload);
		find_value(payload, "state", value, sizeof(value));
		if (strcmp(value, "running") != 0) {
			char message[160] = "";
			find_value(payload, "message", message, sizeof(message));
			if (message[0] != '\0') {
				printf("%s\n", message);
			}
			int failed = strcmp(value, "failed") == 0;
			free(response);
			return failed ? 1 : 0;
		}
		free(response);
		struct timespec delay = {.tv_sec = 0, .tv_nsec = 500000000};
		nanosleep(&delay, NULL);
	}
	fprintf(stderr, "错误：等待任务超时\n");
	return 1;
}

static int submit(const char *request, bool wait) {
	char *response = request_or_die(request);
	if (response == NULL) {
		return 1;
	}
	char *payload = payload_start(response);
	strip_end(payload);
	if (!plain) {
		fputs(payload, stdout);
	}
	free(response);
	if (!wait || no_wait) {
		if (!plain) {
			printf("任务已提交，使用 keynux-pkg status 查看进度。\n");
		}
		return 0;
	}
	return wait_for_job();
}

int main(int argc, char **argv) {
	int index = 1;
	while (index < argc && argv[index][0] == '-') {
		if (strcmp(argv[index], "--socket") == 0 && index + 1 < argc) {
			socket_path = argv[index + 1];
			index += 2;
		} else if (strcmp(argv[index], "--plain") == 0) {
			plain = true;
			index++;
		} else if (strcmp(argv[index], "--no-wait") == 0) {
			no_wait = true;
			index++;
		} else if (strcmp(argv[index], "--help") == 0 ||
				strcmp(argv[index], "-h") == 0) {
			usage();
			return 0;
		} else {
			fprintf(stderr, "未知选项：%s\n", argv[index]);
			return 2;
		}
	}
	if (index >= argc) {
		usage();
		return 2;
	}
	const char *command = argv[index++];
	char request[1024];
	if (strcmp(command, "status") == 0) {
		char *response = request_or_die("STATUS");
		if (response == NULL) return 1;
		char *payload = payload_start(response);
		strip_end(payload);
		int result = print_status(payload, plain);
		free(response);
		return result;
	}
	if (strcmp(command, "apps") == 0) {
		char *response = request_or_die("APPS");
		if (response == NULL) return 1;
		char *payload = payload_start(response);
		strip_end(payload);
		int result = print_apps(payload, plain);
		free(response);
		return result;
	}
	if (strcmp(command, "installed") == 0) {
		char *response = request_or_die("INSTALLED");
		if (response == NULL) return 1;
		char *payload = payload_start(response);
		strip_end(payload);
		int result = print_installed(payload, plain);
		free(response);
		return result;
	}
	if (strcmp(command, "search") == 0) {
		if (index >= argc) {
			fprintf(stderr, "错误：search 需要关键词\n");
			return 2;
		}
		snprintf(request, sizeof(request), "SEARCH\t%s", argv[index]);
		char *response = request_or_die(request);
		if (response == NULL) return 1;
		char *payload = payload_start(response);
		strip_end(payload);
		int result = print_search(payload, plain);
		free(response);
		return result;
	}
	if (strcmp(command, "log") == 0) {
		char *response = request_or_die("LOG");
		if (response == NULL) return 1;
		fputs(payload_start(response), stdout);
		free(response);
		return 0;
	}
	if (strcmp(command, "refresh") == 0) {
		return submit("SYNC", true);
	}
	if (strcmp(command, "install") == 0 || strcmp(command, "remove") == 0) {
		if (index >= argc) {
			fprintf(stderr, "错误：%s 需要包名\n", command);
			return 2;
		}
		if (argc - index > 16) {
			fprintf(stderr, "错误：一次最多处理 16 个软件包\n");
			return 2;
		}
		size_t used = snprintf(request, sizeof(request), "%s",
			strcmp(command, "install") == 0 ? "INSTALL" : "REMOVE");
		for (int i = index; i < argc; i++) {
			if (!kx_pkg_name_valid(argv[i])) {
				fprintf(stderr, "错误：包名不合法：%s\n", argv[i]);
				return 2;
			}
			int written = snprintf(request + used,
				sizeof(request) - used, "\t%s", argv[i]);
			if (written < 0 || (size_t)written >= sizeof(request) - used) {
				fprintf(stderr, "错误：请求过长\n");
				return 2;
			}
			used += (size_t)written;
		}
		return submit(request, true);
	}
	if (strcmp(command, "upgrade") == 0) {
		if (argc - index > 16) {
			fprintf(stderr, "错误：一次最多处理 16 个软件包\n");
			return 2;
		}
		size_t used = snprintf(request, sizeof(request), "UPGRADE");
		for (int i = index; i < argc; i++) {
			if (!kx_pkg_name_valid(argv[i])) {
				fprintf(stderr, "错误：包名不合法：%s\n", argv[i]);
				return 2;
			}
			int written = snprintf(request + used,
				sizeof(request) - used, "\t%s", argv[i]);
			if (written < 0 || (size_t)written >= sizeof(request) - used) {
				fprintf(stderr, "错误：请求过长\n");
				return 2;
			}
			used += (size_t)written;
		}
		return submit(request, true);
	}
	fprintf(stderr, "未知命令：%s\n", command);
	usage();
	return 2;
}
