/* 软件包服务对桌面界面公开的路径与状态字段。 */
#pragma once

#include <stdbool.h>

#define KX_PKG_SOCKET_FILE "/run/keynux/pkg.sock"
#define KX_PKG_STATUS_FILE "/run/keynux/pkg.status"
#define KX_PKG_LOG_FILE "/var/log/keynux/pkg.log"
#define KX_PKG_CATALOG_DIR "/usr/share/keynux/apps"

struct kx_pkg_status {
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
