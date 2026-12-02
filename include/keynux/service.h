/* 网络服务动作：命令行、IPC 与界面共享的枚举。 */
#pragma once

enum kx_service_action {
	KX_SERVICE_START = 0,
	KX_SERVICE_STOP,
	KX_SERVICE_ENABLE,
	KX_SERVICE_DISABLE,
};
