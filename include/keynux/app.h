/* 合成器生命周期入口。 */
#pragma once

#include <stdbool.h>

struct kx_server;

struct kx_server *kx_server_create(const char *config_path, bool headless,
	bool nested);
bool kx_server_run(struct kx_server *server);
void kx_server_terminate(struct kx_server *server);
