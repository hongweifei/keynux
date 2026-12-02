/* 网络服务客户端：封装 keynux-service 的列表读取与动作提交。 */
#include "services_client.h"

#include "keynux/focus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *service_program(void) {
	const char *program = getenv("KEYNUX_SERVICE");
	if (program == NULL || program[0] == '\0') {
		program = "keynux-service";
	}
	return program;
}

static char *next_field(char **cursor) {
	if (cursor == NULL || *cursor == NULL) {
		return NULL;
	}
	char *field = *cursor;
	char *tab = strchr(field, '\t');
	if (tab != NULL) {
		*tab = '\0';
		*cursor = tab + 1;
	} else {
		*cursor = NULL;
	}
	return field;
}

bool kx_service_id_valid(const char *id) {
	if (id == NULL || id[0] == '\0') {
		return false;
	}
	for (const char *cursor = id; *cursor != '\0'; cursor++) {
		if ((*cursor >= 'a' && *cursor <= 'z') ||
				(*cursor >= '0' && *cursor <= '9') ||
				*cursor == '-') {
			continue;
		}
		return false;
	}
	return true;
}

bool kx_service_list_load(struct kx_service_list *list) {
	if (list == NULL) {
		return false;
	}
	memset(list, 0, sizeof(*list));

	char command[256];
	snprintf(command, sizeof(command), "%s --plain list 2>/dev/null",
		service_program());
	FILE *pipe = popen(command, "r");
	if (pipe == NULL) {
		snprintf(list->error, sizeof(list->error),
			"无法启动服务管理命令");
		return false;
	}

	struct kx_service_list loaded = {0};
	char line[768];
	while (loaded.count < KX_SERVICE_MAX_ENTRIES &&
			fgets(line, sizeof(line), pipe)) {
		char *cursor = line;
		char *id = next_field(&cursor);
		char *name = next_field(&cursor);
		char *port = next_field(&cursor);
		char *unit = next_field(&cursor);
		char *installed = next_field(&cursor);
		char *active = next_field(&cursor);
		char *enabled = next_field(&cursor);
		char *description = next_field(&cursor);
		if (id == NULL || name == NULL || port == NULL || unit == NULL ||
				installed == NULL || active == NULL ||
				enabled == NULL || description == NULL ||
				!kx_service_id_valid(id)) {
			continue;
		}
		description[strcspn(description, "\r\n")] = '\0';
		struct kx_service_entry *entry = &loaded.entries[loaded.count];
		snprintf(entry->id, sizeof(entry->id), "%s", id);
		snprintf(entry->name, sizeof(entry->name), "%s", name);
		snprintf(entry->unit, sizeof(entry->unit), "%s", unit);
		entry->port = atoi(port);
		snprintf(entry->description, sizeof(entry->description), "%s",
			description);
		entry->installed = atoi(installed) != 0;
		entry->active = atoi(active) != 0;
		entry->enabled = atoi(enabled) != 0;
		loaded.count++;
	}
	int status = pclose(pipe);
	if (loaded.count == 0) {
		snprintf(loaded.error, sizeof(loaded.error),
			status == 0 ? "服务登记表为空" : "服务管理命令不可用");
		*list = loaded;
		return false;
	}
	*list = loaded;
	return true;
}

const struct kx_service_entry *kx_service_find(
		const struct kx_service_list *list, const char *id) {
	if (list == NULL || id == NULL) {
		return NULL;
	}
	for (int i = 0; i < list->count; i++) {
		if (strcmp(list->entries[i].id, id) == 0) {
			return &list->entries[i];
		}
	}
	return NULL;
}

const char *kx_service_action_name(enum kx_service_action action) {
	switch (action) {
	case KX_SERVICE_START: return "start";
	case KX_SERVICE_STOP: return "stop";
	case KX_SERVICE_ENABLE: return "enable";
	case KX_SERVICE_DISABLE: return "disable";
	default: return "";
	}
}

const char *kx_service_action_verb(enum kx_service_action action) {
	switch (action) {
	case KX_SERVICE_START: return "正在启动";
	case KX_SERVICE_STOP: return "正在停止";
	case KX_SERVICE_ENABLE: return "正在设置开机启用";
	case KX_SERVICE_DISABLE: return "正在设置开机禁用";
	default: return "";
	}
}

bool kx_service_target_reached(const struct kx_service_entry *entry,
		enum kx_service_action action) {
	if (entry == NULL) {
		return true;
	}
	switch (action) {
	case KX_SERVICE_START: return entry->active;
	case KX_SERVICE_STOP: return !entry->active;
	case KX_SERVICE_ENABLE: return entry->enabled;
	case KX_SERVICE_DISABLE: return !entry->enabled;
	default: return true;
	}
}

bool kx_service_submit(const struct kx_service_entry *entry,
		enum kx_service_action action) {
	if (entry == NULL || !entry->installed ||
			!kx_service_id_valid(entry->id)) {
		return false;
	}
	const char *name = kx_service_action_name(action);
	if (name[0] == '\0') {
		return false;
	}
	char command[256];
	snprintf(command, sizeof(command), "%s %s %s", service_program(), name,
		entry->id);
	kx_spawn(command);
	return true;
}
