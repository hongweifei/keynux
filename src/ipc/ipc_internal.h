/* IPC 内部边界：请求解析、状态序列化与命令分发。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

struct kx_server;

bool kx_ipc_request_string(const char *json, const char *key, char *out,
	size_t size);
int kx_ipc_request_int(const char *json, const char *key, int fallback);

char *kx_ipc_state_build(struct kx_server *server);
char *kx_ipc_command_execute(struct kx_server *server, const char *request);
