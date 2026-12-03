/* 输出对象：每块屏幕拥有独立工作区、桌面界面与活动窗口 */
#pragma once

#include <stdint.h>
#include <wayland-server-core.h>

struct kx_server;
struct kx_view;
struct kx_ui;
struct wlr_output;
struct wlr_scene_output;
struct wl_listener;

struct kx_output {
	struct kx_server *server;
	struct wlr_output *output;
	struct wlr_scene_output *scene_output;
	struct kx_ui *ui;

	int x;
	int y;
	int width;
	int height;

	bool primary;
	bool enabled;
	uint64_t last_commit_error_ms;

	struct wl_list views; /* kx_view.output_link */
	struct kx_view *active;
	int view_count;

	struct wl_list link; /* kx_server.outputs */

	struct wl_listener frame;
	struct wl_listener destroy;
};

struct kx_output *kx_output_from_wlr(struct wlr_output *output);
struct kx_output *kx_output_at(struct kx_server *server, double lx, double ly);
int kx_output_view_index(struct kx_output *output, struct kx_view *view);
struct kx_view *kx_output_view_at_index(struct kx_output *output, int index);

void kx_output_add(struct kx_server *server, struct wlr_output *output);
