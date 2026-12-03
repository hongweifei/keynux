#include "keynux/core.h"
#include "keynux/layout.h"

#include "keynux/game.h"
#include "keynux/role.h"
#include "keynux/ui.h"
#include "keynux/output.h"
#include "keynux/view.h"
#include "keynux/text_input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>

static void teardown(struct kx_view *view);

static struct kx_output *view_output(struct kx_view *view) {
	if (view->output != NULL) {
		return view->output;
	}
	return view->server->focused_output != NULL
		? view->server->focused_output : view->server->primary_output;
}

static bool ime_surface_fills_output(struct kx_view *view,
		struct kx_output *output) {
	if (view->surface == NULL || output == NULL) {
		return false;
	}
	int width = view->surface->current.width;
	int height = view->surface->current.height;
	return width > 0 && height > 0 &&
		width * 4 >= output->width * 3 &&
		height * 4 >= output->height * 3;
}

static void apply_ime_geometry(struct kx_view *view) {
	struct kx_output *output = view_output(view);
	if (output == NULL || view->surface == NULL) {
		wlr_scene_node_set_enabled(&view->tree->node, false);
		return;
	}
	int width = view->surface->current.width;
	int height = view->surface->current.height;
	if (width <= 0 || height <= 0) {
		wlr_scene_node_set_enabled(&view->tree->node, false);
		return;
	}

	/* fcitx5 classicui 在缺少弹层承载时会创建铺满输出的窗口。
	 * 把它隐藏，保留输入法本身的文本提交能力，避免整屏黑层。 */
	if (ime_surface_fills_output(view, output)) {
		if (!view->ime_hidden) {
			wlr_log(WLR_INFO, "输入法窗口 %s 铺满输出，保持隐藏",
				view->app_id[0] != '\0' ? view->app_id : view->title);
			view->ime_hidden = true;
		}
		wlr_scene_node_set_enabled(&view->tree->node, false);
		return;
	}

	view->ime_hidden = false;
	int bottom = output->height - view->server->osk_height;
	int x = output->x + (output->width - width) / 2;
	int y = output->y + bottom - height - 4;
	if (x < output->x) {
		x = output->x;
	}
	if (y < output->y + KX_BAR_HEIGHT) {
		y = output->y + KX_BAR_HEIGHT;
	}
	view->geom.x = x;
	view->geom.y = y;
	view->geom.width = width;
	view->geom.height = height;
	wlr_scene_node_set_position(&view->tree->node, x, y);
	wlr_scene_node_set_enabled(&view->tree->node, true);
}

void kx_view_refresh_role(struct kx_view *view) {
	if (view == NULL || view->ime_window) {
		return;
	}
	const char *app_id = view->app_id;
	const char *title = view->title;
	if (view->xdg_toplevel != NULL) {
		app_id = view->xdg_toplevel->app_id;
		title = view->xdg_toplevel->title;
	} else if (view->xwayland_surface != NULL) {
		app_id = view->xwayland_surface->class;
		title = view->xwayland_surface->title;
	}
	if (!kx_role_is_input_method(app_id, title)) {
		return;
	}

	view->ime_window = true;
	view->fullscreen = false;
	view->floating = false;
	bool was_mapped = view->mapped;
	if (view->linked) {
		kx_layout_remove_view(view->server, view);
	}
	if (view->output_linked) {
		wl_list_remove(&view->output_link);
		view->output_linked = false;
	}
	for (int i = 0; i < 4; i++) {
		if (view->frame[i] != NULL) {
			wlr_scene_node_set_enabled(&view->frame[i]->node, false);
		}
	}
	wlr_scene_node_reparent(&view->tree->node, view->server->ime_tree);
	view->output = view_output(view);
	view->mapped = was_mapped;
	apply_ime_geometry(view);
	wlr_log(WLR_INFO, "识别输入法窗口 %s（%s），移出窗口布局",
		view->app_id[0] != '\0' ? view->app_id : view->title,
		view->xdg_toplevel != NULL ? "xdg" : "xwayland");
}

static void update_title(struct kx_view *view) {
	const char *title = NULL;
	const char *app_id = NULL;

	if (view->xdg_toplevel != NULL) {
		title = view->xdg_toplevel->title;
		app_id = view->xdg_toplevel->app_id;
	} else if (view->xwayland_surface != NULL) {
		title = view->xwayland_surface->title;
		app_id = view->xwayland_surface->class;
	}

	snprintf(view->title, sizeof(view->title), "%s",
		title != NULL && *title != '\0' ? title :
		(app_id != NULL && *app_id != '\0' ? app_id : "未命名"));
	snprintf(view->app_id, sizeof(view->app_id), "%s",
		app_id != NULL ? app_id : "");

	kx_ui_update_all(view->server);
}

static void handle_view_map(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, map);
	if (view->mapped) {
		return;
	}
	view->mapped = true;
	update_title(view);
	kx_view_refresh_role(view);
	if (view->ime_window) {
		view->mapped = true;
		return;
	}
	kx_layout_add_view(view->server, view);
}

static void handle_view_unmap(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, unmap);
	if (!view->mapped) {
		return;
	}
	view->mapped = false;
	kx_layout_remove_view(view->server, view);
	if (view->ime_window) {
		wlr_scene_node_set_enabled(&view->tree->node, false);
	}
}

static void handle_view_commit(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, commit);

	if (view->ime_window) {
		apply_ime_geometry(view);
		return;
	}

	/* 客户端首次提交后才会接受配置，此时下发初始尺寸驱动其映射 */
	if (!view->configured && view->xdg_toplevel != NULL &&
			view->xdg_toplevel->base->initialized) {
		view->configured = true;
		kx_view_apply_geometry(view);
		return;
	}

	if (view->scale_mode != KX_SCALE_NATIVE && view->active) {
		kx_view_refresh_scale(view);
	}
}

static void handle_view_set_title(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, set_title);
	update_title(view);
	kx_view_refresh_role(view);
}

static void handle_view_set_app_id(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, set_app_id);
	update_title(view);
	kx_view_refresh_role(view);
}

static void handle_view_request_fullscreen(struct wl_listener *listener,
		void *data) {
	struct kx_view *view = wl_container_of(listener, view, request_fullscreen);
	if (view->xdg_toplevel == NULL) {
		return;
	}
	bool fullscreen = view->xdg_toplevel->requested.fullscreen;
	view->fullscreen = fullscreen;
	if (fullscreen) {
		kx_game_enter(view->server, view);
	} else if (view->server->game_view == view) {
		kx_game_exit(view->server);
	}
	/* 接受请求，由游戏直通接管全屏几何与桌面层隐藏 */
	wlr_xdg_toplevel_set_fullscreen(view->xdg_toplevel, fullscreen);
}

static void handle_xwayland_request_fullscreen(struct wl_listener *listener,
		void *data) {
	struct kx_view *view = wl_container_of(listener, view, request_fullscreen);
	if (view->xwayland_surface == NULL) {
		return;
	}
	bool fullscreen = view->xwayland_surface->fullscreen;
	view->fullscreen = fullscreen;
	if (fullscreen) {
		kx_game_enter(view->server, view);
	} else if (view->server->game_view == view) {
		kx_game_exit(view->server);
	}
	wlr_xwayland_surface_set_fullscreen(view->xwayland_surface, fullscreen);
}

static void handle_view_map_request(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, map_request);
	kx_view_apply_geometry(view);
}

/* 客户端资源先于 wlr_surface 销毁，先摘除挂在资源上的监听 */
static void handle_resource_destroy(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, resource_destroy);
	teardown(view);
}

static void teardown(struct kx_view *view) {
	if (view->torn_down) {
		return;
	}
	view->torn_down = true;

	if (view->xdg_listeners) {
		wl_list_remove(&view->set_title.link);
		wl_list_remove(&view->set_app_id.link);
		wl_list_remove(&view->request_fullscreen.link);
		wl_list_remove(&view->resource_destroy.link);
		view->xdg_listeners = false;
	}
	if (view->xwl_listeners) {
		wl_list_remove(&view->set_title.link);
		wl_list_remove(&view->set_app_id.link);
		wl_list_remove(&view->request_fullscreen.link);
		wl_list_remove(&view->map_request.link);
		wl_list_remove(&view->resource_destroy.link);
		view->xwl_listeners = false;
	}

	if (view->surface_listeners) {
		wl_list_remove(&view->map.link);
		wl_list_remove(&view->unmap.link);
		wl_list_remove(&view->commit.link);
		wl_list_remove(&view->destroy.link);
		view->surface_listeners = false;
	}

	if (view->linked) {
		view->mapped = false;
		kx_layout_remove_view(view->server, view);
	} else if (view->output_linked) {
		wl_list_remove(&view->output_link);
		view->output_linked = false;
	}
	kx_view_destroy_scale(view);
	wlr_scene_node_destroy(&view->tree->node);
	free(view);
}

static void handle_view_destroy(struct wl_listener *listener, void *data) {
	struct kx_view *view = wl_container_of(listener, view, destroy);
	teardown(view);
}

static void update_frame(struct kx_view *view) {
	for (int i = 0; i < 4; i++) {
		if (view->frame[i] == NULL) {
			continue;
		}
		uint32_t color = view->active ? 0xff5b9cff : 0xff26344a;
		wlr_scene_rect_set_color(view->frame[i], (float[]){
			((color >> 16) & 0xff) / 255.0f,
			((color >> 8) & 0xff) / 255.0f,
			(color & 0xff) / 255.0f,
			((color >> 24) & 0xff) / 255.0f,
		});
	}
}

static void common_init(struct kx_view *view, struct kx_server *server) {
	view->server = server;
	view->scale_mode = server->config.scale_mode;
	view->geom.width = server->config.default_width;
	view->geom.height = server->config.default_height;
	view->req_width = server->config.default_width;
	view->req_height = server->config.default_height;

	view->map.notify = handle_view_map;
	view->unmap.notify = handle_view_unmap;
	view->commit.notify = handle_view_commit;
	view->destroy.notify = handle_view_destroy;
	view->set_title.notify = handle_view_set_title;
	view->set_app_id.notify = handle_view_set_app_id;
	view->request_fullscreen.notify = handle_view_request_fullscreen;
	view->map_request.notify = handle_view_map_request;
	view->resource_destroy.notify = handle_resource_destroy;

	for (int i = 0; i < 4; i++) {
		view->frame[i] = wlr_scene_rect_create(view->tree, 1, 1,
			(float[]){0.15f, 0.20f, 0.29f, 1.0f});
		if (view->frame[i] != NULL) {
			wlr_scene_node_set_enabled(&view->frame[i]->node, true);
		}
	}

	if (view->surface == NULL) {
		return;
	}
	wl_signal_add(&view->surface->events.map, &view->map);
	wl_signal_add(&view->surface->events.unmap, &view->unmap);
	wl_signal_add(&view->surface->events.commit, &view->commit);
	wl_signal_add(&view->surface->events.destroy, &view->destroy);
	view->surface_listeners = true;
}

void kx_view_create_ime_overlay(struct kx_server *server,
		struct wlr_surface *surface, int x, int y, int width, int height) {
	if (server == NULL || surface == NULL) {
		return;
	}
	struct kx_output *output = server->focused_output != NULL
		? server->focused_output : server->primary_output;
	struct wlr_scene_tree *tree =
		wlr_scene_subsurface_tree_create(server->ime_tree, surface);
	if (tree == NULL) {
		return;
	}
	int surface_width = surface->current.width;
	int surface_height = surface->current.height;
	if (surface_width <= 0) {
		surface_width = width;
	}
	if (surface_height <= 0) {
		surface_height = height;
	}
	if (output != NULL && surface_width * 4 >= output->width * 3 &&
			surface_height * 4 >= output->height * 3) {
		wlr_scene_node_set_enabled(&tree->node, false);
		wlr_log(WLR_INFO, "输入法覆盖层铺满输出，保持隐藏");
		return;
	}
	wlr_scene_node_set_position(&tree->node, x, y);
}

struct kx_view *kx_view_create_xdg(struct kx_server *server,
		struct wlr_xdg_toplevel *toplevel) {
	struct kx_view *view = calloc(1, sizeof(*view));
	if (view == NULL) {
		return NULL;
	}

	view->tree = wlr_scene_tree_create(server->view_tree);
	view->content = wlr_scene_xdg_surface_create(view->tree, toplevel->base);
	view->xdg_toplevel = toplevel;
	view->surface = toplevel->base->surface;
	common_init(view, server);

	wl_signal_add(&toplevel->events.set_title, &view->set_title);
	wl_signal_add(&toplevel->events.set_app_id, &view->set_app_id);
	wl_signal_add(&toplevel->events.request_fullscreen,
		&view->request_fullscreen);
	wl_signal_add(&toplevel->events.destroy, &view->resource_destroy);
	view->xdg_listeners = true;

	toplevel->base->data = view;

	view->geom.width = server->config.default_width;
	view->geom.height = server->config.default_height;

	return view;
}

struct kx_view *kx_view_create_xwayland(struct kx_server *server,
		struct wlr_xwayland_surface *xsurface) {
	struct kx_view *view = calloc(1, sizeof(*view));
	if (view == NULL) {
		return NULL;
	}

	view->tree = wlr_scene_tree_create(server->view_tree);
	view->content = xsurface->surface != NULL
		? wlr_scene_subsurface_tree_create(view->tree, xsurface->surface)
		: wlr_scene_tree_create(view->tree);
	view->xwayland_surface = xsurface;
	view->surface = xsurface->surface;
	common_init(view, server);
	view->request_fullscreen.notify = handle_xwayland_request_fullscreen;

	wl_signal_add(&xsurface->events.set_title, &view->set_title);
	wl_signal_add(&xsurface->events.set_class, &view->set_app_id);
	wl_signal_add(&xsurface->events.map_request, &view->map_request);
	wl_signal_add(&xsurface->events.request_fullscreen,
		&view->request_fullscreen);
	wl_signal_add(&xsurface->events.destroy, &view->resource_destroy);
	view->xwl_listeners = true;

	view->geom.width = server->config.default_width;
	view->geom.height = server->config.default_height;

	if (xsurface->surface != NULL) {
		wlr_xwayland_surface_configure(xsurface, view->geom.x, view->geom.y,
			view->geom.width, view->geom.height);
	}

	return view;
}

void kx_view_activate(struct kx_view *view, bool active) {
	if (view == NULL) {
		return;
	}
	if (view->ime_window) {
		/* 输入法窗口只显示候选内容，不参与应用焦点与键盘。 */
		return;
	}
	view->active = active;
	struct kx_output *output = view->output;
	/* 外接屏进入平铺画布后，非活动窗口仍要保留在场景里 */
	bool tiled = output != NULL && output->width >= 1000;
	wlr_scene_node_set_enabled(&view->tree->node, active || tiled);
	update_frame(view);

	if (active) {
		kx_view_apply_geometry(view);
	}

	if (view->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_activated(view->xdg_toplevel, active);
	} else if (view->xwayland_surface != NULL) {
		if (active) {
			wlr_xwayland_surface_activate(view->xwayland_surface, true);
		}
		wlr_xwayland_surface_configure(view->xwayland_surface, view->geom.x,
			view->geom.y, view->geom.width, view->geom.height);
	}

	if (!active) {
		return;
	}

	struct kx_server *server = view->server;
	if (server->active != view) {
		return;
	}
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
	if (keyboard != NULL && view->surface != NULL) {
		wlr_seat_keyboard_notify_enter(server->seat, view->surface,
			keyboard->keycodes, keyboard->num_keycodes, &keyboard->modifiers);
	}
	/* 文本输入焦点独立于物理键盘：屏幕键盘尚未创建时，
	 * 输入法也应当收到 enter 并激活。 */
	kx_text_input_set_focus(server, view->surface);
}

void kx_view_close(struct kx_view *view) {
	if (view->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_send_close(view->xdg_toplevel);
	} else if (view->xwayland_surface != NULL) {
		wlr_xwayland_surface_close(view->xwayland_surface);
	}
}

void kx_view_apply_geometry(struct kx_view *view) {
	if (view == NULL) {
		return;
	}
	if (view->ime_window) {
		apply_ime_geometry(view);
		return;
	}
	struct kx_output *output = view->output;
	if (output == NULL) {
		return;
	}

	/* 游戏直通：窗口铺满输出，隐藏边框，只保留客户端内容 */
	if (view->fullscreen) {
		view->geom.x = output->x;
		view->geom.y = output->y;
		view->geom.width = output->width;
		view->geom.height = output->height;
		wlr_scene_node_set_position(&view->tree->node, view->geom.x,
			view->geom.y);
		for (int i = 0; i < 4; i++) {
			if (view->frame[i] != NULL) {
				wlr_scene_node_set_enabled(&view->frame[i]->node, false);
			}
		}
		wlr_scene_node_set_enabled(&view->content->node, true);
		if (view->scaled != NULL) {
			wlr_scene_node_set_enabled(&view->scaled->node, false);
		}
		if (view->xdg_toplevel != NULL &&
				view->xdg_toplevel->base->initialized) {
			wlr_xdg_toplevel_set_size(view->xdg_toplevel,
				view->geom.width, view->geom.height);
		} else if (view->xwayland_surface != NULL) {
			wlr_xwayland_surface_configure(view->xwayland_surface, 0, 0,
				view->geom.width, view->geom.height);
		}
		kx_text_input_refresh(view->server);
		return;
	}

	if (view->floating) {
		view->geom = view->float_geom;
	} else {
		int bar = kx_layout_bar_height_for(output);
		int index = kx_output_view_index(output, view);
		if (index < 0) {
			index = 0;
		}
		int count = output->view_count > 0 ? output->view_count : 1;

		/* 掌机屏只展示一个窗口；外接大屏把同一工作区的窗口并排铺开 */
		if (output->width >= 1000 && count > 1) {
			int margin = 8;
			int gap = 8;
			int available = output->width - margin * 2 - gap * (count - 1);
			int column = available / count;
			if (column < 220) {
				column = 220;
			}
			view->geom.x = output->x + margin + index * (column + gap);
			view->geom.y = output->y + bar + margin;
			view->geom.width = column;
			view->geom.height = output->height - bar - margin * 2;
		} else {
			int margin = 6;
			view->geom.x = output->x + margin;
			view->geom.y = output->y + bar + margin;
			view->geom.width = output->width - margin * 2;
			view->geom.height = output->height - bar - margin * 2;
		}
	}
	if (view->geom.width < 1) {
		view->geom.width = output->width;
	}
	if (view->geom.height < 1) {
		view->geom.height = output->height;
	}

	wlr_scene_node_set_position(&view->tree->node, view->geom.x,
		view->geom.y);
	if (view->frame[0] != NULL) {
		for (int i = 0; i < 4; i++) {
			wlr_scene_node_set_enabled(&view->frame[i]->node, true);
		}
		wlr_scene_rect_set_size(view->frame[0], view->geom.width, 1);
		wlr_scene_node_set_position(&view->frame[0]->node, 0, 0);
		wlr_scene_rect_set_size(view->frame[1], view->geom.width, 1);
		wlr_scene_node_set_position(&view->frame[1]->node, 0,
			view->geom.height - 1);
		wlr_scene_rect_set_size(view->frame[2], 1, view->geom.height);
		wlr_scene_node_set_position(&view->frame[2]->node, 0, 0);
		wlr_scene_rect_set_size(view->frame[3], 1, view->geom.height);
		wlr_scene_node_set_position(&view->frame[3]->node,
			view->geom.width - 1, 0);
	}
	update_frame(view);

	if (view->scale_mode == KX_SCALE_NATIVE) {
		wlr_scene_node_set_enabled(&view->content->node, true);
		if (view->scaled != NULL) {
			wlr_scene_node_set_enabled(&view->scaled->node, false);
		}
		if (view->xdg_toplevel != NULL &&
				view->xdg_toplevel->base->initialized) {
			wlr_xdg_toplevel_set_size(view->xdg_toplevel,
				view->geom.width, view->geom.height);
		} else if (view->xwayland_surface != NULL) {
			wlr_xwayland_surface_configure(view->xwayland_surface, 0, 0,
				view->geom.width, view->geom.height);
		}
	} else {
		wlr_scene_node_set_enabled(&view->content->node, false);
		kx_view_refresh_scale(view);
	}
	kx_text_input_refresh(view->server);
}

void kx_view_set_scale_mode(struct kx_view *view, enum kx_scale_mode mode) {
	if (view->scale_mode == mode) {
		return;
	}
	view->scale_mode = mode;
	kx_view_apply_geometry(view);
	kx_ui_update_all(view->server);
}

void kx_view_toggle_zoom(struct kx_view *view) {
	switch (view->scale_mode) {
	case KX_SCALE_NATIVE:
		kx_view_set_scale_mode(view, KX_SCALE_FIT);
		break;
	case KX_SCALE_FIT:
		kx_view_set_scale_mode(view, KX_SCALE_STRETCH);
		break;
	default:
		kx_view_set_scale_mode(view, KX_SCALE_NATIVE);
		break;
	}
}

const char *kx_view_title(struct kx_view *view) {
	return view->title;
}
