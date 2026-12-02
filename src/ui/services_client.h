/* 网络服务客户端：读取登记表状态并提交 systemd 动作，不依赖 LVGL。 */
#pragma once

#include "keynux/service.h"

#include <stdbool.h>
#include <stddef.h>

#define KX_SERVICE_ID_MAX 16
#define KX_SERVICE_NAME_MAX 32
#define KX_SERVICE_UNIT_MAX 48
#define KX_SERVICE_PACKAGE_MAX 48
#define KX_SERVICE_DESCRIPTION_MAX 64
#define KX_SERVICE_MAX_ENTRIES 12
#define KX_SERVICE_ERROR_MAX 96

struct kx_service_entry {
	char id[KX_SERVICE_ID_MAX];
	char name[KX_SERVICE_NAME_MAX];
	char unit[KX_SERVICE_UNIT_MAX];
	char package[KX_SERVICE_PACKAGE_MAX];
	int port;
	char description[KX_SERVICE_DESCRIPTION_MAX];
	bool installed;
	bool active;
	bool enabled;
};

struct kx_service_list {
	struct kx_service_entry entries[KX_SERVICE_MAX_ENTRIES];
	int count;
	char error[KX_SERVICE_ERROR_MAX];
};

bool kx_service_id_valid(const char *id);
bool kx_service_list_load(struct kx_service_list *list);
const struct kx_service_entry *kx_service_find(
	const struct kx_service_list *list, const char *id);
const char *kx_service_action_name(enum kx_service_action action);
const char *kx_service_action_verb(enum kx_service_action action);
bool kx_service_target_reached(const struct kx_service_entry *entry,
	enum kx_service_action action);
bool kx_service_submit(const struct kx_service_entry *entry,
	enum kx_service_action action);
