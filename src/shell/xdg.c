/* XDG 与 XWayland 协议接入：窗口、装饰与 X11 表面生命周期。
 * XDG 弹层由 popup.c 独立承载。 */
#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/output.h"
#include "keynux/role.h"
#include "keynux/ui.h"
#include "keynux/view.h"
#include "keynux/xdg.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/xwayland.h>
#include <wlr/util/log.h>

static void handle_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *toplevel = data;
	wlr_log(WLR_INFO, "新 Wayland 窗口 app_id=%s title=%s",
		toplevel->app_id != NULL ? toplevel->app_id : "",
		toplevel->title != NULL ? toplevel->title : "");
	kx_view_create_xdg(server, toplevel);
}


struct kx_decoration {
	struct wl_listener request_mode;
	struct wl_listener destroy;
};

static void handle_decoration_destroy(struct wl_listener *listener, void *data) {
	struct kx_decoration *decoration =
		wl_container_of(listener, decoration, destroy);
	wl_list_remove(&decoration->request_mode.link);
	wl_list_remove(&decoration->destroy.link);
	free(decoration);
}

struct kx_pending_decoration {
	struct wl_listener commit;
	struct wlr_xdg_toplevel_decoration_v1 *deco;
};

static void apply_decoration(struct wlr_xdg_toplevel_decoration_v1 *deco) {
	/* 小屏没有拖拽与边框需求，统一由合成器接管 */
	wlr_xdg_toplevel_decoration_v1_set_mode(deco,
		WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static void handle_pending_decoration_commit(struct wl_listener *listener,
		void *data) {
	struct kx_pending_decoration *pending =
		wl_container_of(listener, pending, commit);
	if (pending->deco->toplevel->base->initialized) {
		wl_list_remove(&pending->commit.link);
		apply_decoration(pending->deco);
		free(pending);
	}
}

static void handle_decoration_request_mode(struct wl_listener *listener,
		void *data) {
	struct kx_decoration *decoration =
		wl_container_of(listener, decoration, request_mode);
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;

	if (deco->toplevel->base->initialized) {
		apply_decoration(deco);
		return;
	}

	/* 首次提交前面下发 configure 会触发断言，推迟到初始化完成 */
	struct kx_pending_decoration *pending = calloc(1, sizeof(*pending));
	if (pending == NULL) {
		return;
	}
	pending->deco = deco;
	pending->commit.notify = handle_pending_decoration_commit;
	wl_signal_add(&deco->toplevel->base->surface->events.commit,
		&pending->commit);
}

static void handle_new_toplevel_decoration(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_toplevel_decoration);
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;

	struct kx_decoration *decoration = calloc(1, sizeof(*decoration));
	if (decoration == NULL) {
		return;
	}
	decoration->request_mode.notify = handle_decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &decoration->request_mode);
	decoration->destroy.notify = handle_decoration_destroy;
	wl_signal_add(&deco->events.destroy, &decoration->destroy);

	handle_decoration_request_mode(&decoration->request_mode, deco);
}


static void handle_new_xwayland_surface(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_xwayland_surface);
	struct wlr_xwayland_surface *xsurface = data;

	if (kx_role_is_input_method(xsurface->class, xsurface->title)) {
		/* XWayland 输入法窗口没有 override_redirect 时同样不能进入布局；
		 * override_redirect 的表面直接放入输入法层。 */
		if (xsurface->override_redirect) {
			kx_view_create_ime_overlay(server, xsurface->surface,
				xsurface->x, xsurface->y, xsurface->width, xsurface->height);
			return;
		}
	}
	if (xsurface->override_redirect) {
		/* 菜单、提示框直接进入场景，不参与标签管理 */
		if (xsurface->surface != NULL) {
			struct wlr_scene_tree *tree = wlr_scene_subsurface_tree_create(
				server->overlay_tree, xsurface->surface);
			if (tree != NULL) {
				wlr_scene_node_set_position(&tree->node, xsurface->x,
					xsurface->y);
			}
		}
		return;
	}
	wlr_log(WLR_INFO, "新 X11 窗口 class=%s title=%s",
		xsurface->class != NULL ? xsurface->class : "",
		xsurface->title != NULL ? xsurface->title : "");
	kx_view_create_xwayland(server, xsurface);
}

static void handle_xwayland_ready(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, xwayland_ready);
	wlr_xwayland_set_seat(server->xwayland, server->seat);
	if (server->xwayland->display_name != NULL) {
		setenv("DISPLAY", server->xwayland->display_name, 1);
	}
	wlr_log(WLR_INFO, "XWayland 就绪，DISPLAY=%s",
		server->xwayland->display_name != NULL ?
		server->xwayland->display_name : "(未知)");
}


void kx_xdg_init(struct kx_server *server) {
	server->new_xdg_toplevel.notify = handle_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel,
		&server->new_xdg_toplevel);

	server->new_toplevel_decoration.notify = handle_new_toplevel_decoration;
	wl_signal_add(&server->decoration_manager->events.new_toplevel_decoration,
		&server->new_toplevel_decoration);

	server->new_xwayland_surface.notify = handle_new_xwayland_surface;
	wl_signal_add(&server->xwayland->events.new_surface,
		&server->new_xwayland_surface);

	server->xwayland_ready.notify = handle_xwayland_ready;
	wl_signal_add(&server->xwayland->events.ready, &server->xwayland_ready);
}
