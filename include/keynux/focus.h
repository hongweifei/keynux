/* 焦点、命中测试与进程启动。 */
#pragma once

#include <stdbool.h>

struct kx_server;
struct kx_output;
struct kx_view;
struct wlr_surface;

struct kx_view *kx_server_view_at(struct kx_server *server, double lx, double ly,
	struct wlr_surface **surface, double *sx, double *sy);
void kx_server_focus_output(struct kx_server *server,
	struct kx_output *output);
void kx_server_focus_view(struct kx_server *server, struct kx_view *view);
void kx_spawn(const char *command);
void kx_server_pointer_motion(struct kx_server *server);
