/* 应用管理客户端：封装 keynux-pkg 清单读取、状态文件与动作提交。 */
#include "appmgr_client.h"

#include "keynux/focus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_field(char *out, size_t size, const char *value) {
	snprintf(out, size, "%s", value != NULL ? value : "");
}

bool kx_appmgr_list_load(struct kx_appmgr_list *list) {
	if (list == NULL) {
		return false;
	}
	list->count = 0;
	list->error[0] = '\0';
	FILE *pipe = popen("keynux-pkg --plain apps", "r");
	if (pipe == NULL) {
		snprintf(list->error, sizeof(list->error),
			"无法启动软件包客户端");
		return false;
	}
	char line[512];
	while (fgets(line, sizeof(line), pipe) != NULL &&
			list->count < KX_APPMGR_MAX_APPS) {
		size_t length = strlen(line);
		while (length > 0 && (line[length - 1] == '\n' ||
				line[length - 1] == '\r')) {
			line[--length] = '\0';
		}
		if (line[0] == '\0') {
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
		if (count < 7) {
			continue;
		}
		struct kx_app_entry *entry = &list->entries[list->count++];
		copy_field(entry->id, sizeof(entry->id), fields[0]);
		copy_field(entry->name, sizeof(entry->name), fields[1]);
		copy_field(entry->package, sizeof(entry->package), fields[2]);
		copy_field(entry->requires, sizeof(entry->requires), fields[7]);
		copy_field(entry->version, sizeof(entry->version), fields[3]);
		entry->installed = atoi(fields[4]) != 0;
		copy_field(entry->comment, sizeof(entry->comment), fields[5]);
		copy_field(entry->category, sizeof(entry->category), fields[6]);
	}
	int code = pclose(pipe);
	if (code != 0) {
		snprintf(list->error, sizeof(list->error),
			"软件包服务未运行，应用清单暂不可用");
	}
	if (list->count == 0 && list->error[0] == '\0') {
		snprintf(list->error, sizeof(list->error), "应用清单为空");
	}
	return list->count > 0;
}

void kx_appmgr_read_status(struct kx_pkg_status *status) {
	if (status == NULL) {
		return;
	}
	memset(status, 0, sizeof(*status));
	status->battery = -1;
	FILE *file = fopen(KX_PKG_STATUS_FILE, "r");
	if (file == NULL) {
		return;
	}
	char line[256];
	while (fgets(line, sizeof(line), file) != NULL) {
		char *equals = strchr(line, '=');
		if (equals == NULL) {
			continue;
		}
		*equals = '\0';
		char *value = equals + 1;
		char *newline = strchr(value, '\n');
		if (newline != NULL) {
			*newline = '\0';
		}
		if (strcmp(line, "state") == 0) {
			snprintf(status->state, sizeof(status->state), "%s", value);
		} else if (strcmp(line, "action") == 0) {
			snprintf(status->action, sizeof(status->action), "%s", value);
		} else if (strcmp(line, "message") == 0) {
			snprintf(status->message, sizeof(status->message), "%s",
				value);
		} else if (strcmp(line, "updated") == 0) {
			snprintf(status->updated, sizeof(status->updated), "%s",
				value);
		} else if (strcmp(line, "packages") == 0) {
			status->packages = atoi(value);
		} else if (strcmp(line, "upgradable") == 0) {
			status->upgradable = atoi(value);
		} else if (strcmp(line, "disk") == 0) {
			status->disk_mb = atoi(value);
		} else if (strcmp(line, "battery") == 0) {
			status->battery = atoi(value);
		} else if (strcmp(line, "batteryState") == 0) {
			snprintf(status->battery_state,
				sizeof(status->battery_state), "%s", value);
		}
	}
	fclose(file);
}

bool kx_appmgr_package_valid(const char *package) {
	if (package == NULL || *package == '\0' || strlen(package) > 63) {
		return false;
	}
	for (const unsigned char *cursor = (const unsigned char *)package;
			*cursor != '\0'; cursor++) {
		if (!((*cursor >= 'a' && *cursor <= 'z') ||
				(*cursor >= 'A' && *cursor <= 'Z') ||
				(*cursor >= '0' && *cursor <= '9') ||
				*cursor == '@' || *cursor == '.' || *cursor == '_' ||
				*cursor == '+' || *cursor == '-')) {
			return false;
		}
	}
	return true;
}

bool kx_appmgr_submit(const struct kx_app_entry *entry, bool remove) {
	if (entry == NULL || !kx_appmgr_package_valid(entry->package)) {
		return false;
	}
	char command[512];
	int used = snprintf(command, sizeof(command), "keynux-pkg --no-wait %s %s",
		remove ? "remove" : "install", entry->package);
	if (used < 0 || (size_t)used >= sizeof(command)) {
		return false;
	}
	if (!remove && entry->requires[0] != '\0') {
		char requires[sizeof(entry->requires)];
		snprintf(requires, sizeof(requires), "%s", entry->requires);
		char *save = NULL;
		for (char *token = strtok_r(requires, " ", &save); token != NULL;
				token = strtok_r(NULL, " ", &save)) {
			if (!kx_appmgr_package_valid(token)) {
				return false;
			}
			int written = snprintf(command + used, sizeof(command) - used,
				" %s", token);
			if (written < 0 || (size_t)written >= sizeof(command) - used) {
				return false;
			}
			used += written;
		}
	}
	kx_spawn(command);
	return true;
}

bool kx_appmgr_upgrade(void) {
	kx_spawn("keynux-pkg --no-wait upgrade");
	return true;
}

bool kx_appmgr_refresh(void) {
	kx_spawn("keynux-pkg --no-wait refresh");
	return true;
}
