/* 应用管理客户端：读取应用清单与软件包状态，提交安装或卸载动作。 */
#pragma once

#include "keynux/pkg.h"

#include <stdbool.h>

#define KX_APPMGR_MAX_APPS 64
#define KX_APPMGR_ROWS 5

struct kx_app_entry {
	char id[32];
	char name[64];
	char package[64];
	char requires[96];
	char version[32];
	char comment[96];
	char category[24];
	bool installed;
};

struct kx_appmgr_list {
	struct kx_app_entry entries[KX_APPMGR_MAX_APPS];
	int count;
	char error[160];
};

bool kx_appmgr_list_load(struct kx_appmgr_list *list);
void kx_appmgr_read_status(struct kx_pkg_status *status);
bool kx_appmgr_package_valid(const char *package);
bool kx_appmgr_submit(const struct kx_app_entry *entry, bool remove);
bool kx_appmgr_upgrade(void);
bool kx_appmgr_refresh(void);
