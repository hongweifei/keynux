#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/layout.h"

#include "keynux/game.h"
#include "keynux/input.h"
#include "keynux/output.h"
#include "keynux/ui.h"
#include "keynux/view.h"

#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>
#include <wlr/xwayland.h>

static void set_client_fullscreen(struct kx_view *view, bool fullscreen) {
	if (view->xdg_toplevel != NULL) {
		wlr_xdg_toplevel_set_fullscreen(view->xdg_toplevel, fullscreen);
	} else if (view->xwayland_surface != NULL &&
			view->xwayland_surface->surface != NULL) {
		wlr_xwayland_surface_set_fullscreen(view->xwayland_surface, fullscreen);
	}
}

static void set_other_views(struct kx_view *game, bool hidden) {
	struct kx_output *output = game->output;
	if (output == NULL) {
		return;
	}
	bool tiled = output->width >= 1000;
	struct kx_view *view;
	wl_list_for_each(view, &output->views, output_link) {
		if (view == game) {
			continue;
		}
		wlr_scene_node_set_enabled(&view->tree->node,
			hidden ? false : (view->active || tiled));
	}
}

bool kx_game_enter(struct kx_server *server, struct kx_view *view) {
	if (server == NULL || view == NULL) {
		return false;
	}
	if (server->game_mode && server->game_view == view) {
		return true;
	}
	if (!view->mapped || view->output == NULL) {
		/* 全屏请求可能早于 map，先记下状态，布局完成后由 layout 接管 */
		view->fullscreen = true;
		return false;
	}
	if (server->game_mode) {
		kx_game_exit(server);
	}

	view->game_geom = view->geom;
	view->game_scale = view->scale_mode;
	view->game_saved_floating = view->floating;
	view->fullscreen = true;
	view->floating = false;
	view->scale_mode = KX_SCALE_NATIVE;

	server->game_mode = true;
	server->game_view = view;
	set_client_fullscreen(view, true);
	wlr_scene_node_set_enabled(&view->tree->node, true);
	set_other_views(view, true);
	kx_ui_set_game_mode(view->output->ui, true);
	kx_input_set_game_mode(server->input, true);
	kx_view_apply_geometry(view);
	kx_server_focus_view(server, view);
	if (view->surface != NULL) {
		wlr_seat_pointer_notify_enter(server->seat, view->surface,
			view->output->width / 2, view->output->height / 2);
		wlr_seat_pointer_notify_frame(server->seat);
	}
	kx_ui_update_all(server);
	wlr_log(WLR_INFO, "游戏直通开启：%s（%dx%d）", kx_view_title(view),
		view->output->width, view->output->height);
	return true;
}

void kx_game_exit(struct kx_server *server) {
	if (server == NULL) {
		return;
	}
	struct kx_view *view = server->game_view;
	if (!server->game_mode && view == NULL) {
		return;
	}
	server->game_mode = false;
	server->game_view = NULL;
	kx_input_set_game_mode(server->input, false);

	if (view != NULL) {
		view->fullscreen = false;
		view->floating = view->game_saved_floating;
		view->scale_mode = view->game_scale;
		if (view->floating) {
			view->float_geom = view->game_geom;
		}
		set_client_fullscreen(view, false);
		if (view->output != NULL) {
			kx_ui_set_game_mode(view->output->ui, false);
			set_other_views(view, false);
			wlr_scene_node_set_enabled(&view->tree->node, true);
		}
		if (view->mapped) {
			kx_view_apply_geometry(view);
		}
	}

	kx_layout_relayout(server);
	kx_ui_update_all(server);
	wlr_log(WLR_INFO, "游戏直通关闭");
}

bool kx_game_is_active(struct kx_server *server) {
	return server != NULL && server->game_mode && server->game_view != NULL;
}
