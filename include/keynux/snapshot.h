/* 场景截图，用于调试与自动化验证。 */
#pragma once

#include <stdbool.h>

struct kx_server;
struct kx_output;

bool kx_server_screenshot(struct kx_server *server, const char *path);
bool kx_server_screenshot_output(struct kx_server *server,
	struct kx_output *output, const char *path);
