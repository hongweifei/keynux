/* XDG 与 XWayland 协议接入：窗口、弹层、装饰与 X11 表面生命周期。 */
#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/output.h"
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

struct kx_popup_configure_task {
	struct wl_event_source *idle;
	struct wlr_xdg_surface *xdg_surface;
};

static void send_popup_configure(void *data) {
	struct kx_popup_configure_task *task = data;
	wlr_xdg_surface_schedule_configure(task->xdg_surface);
	wl_event_source_remove(task->idle);
	free(task);
}

static void handle_new_popup_shell(struct wl_listener *listener, void *data) {
	struct kx_server *server = wl_container_of(listener, server, new_popup);
	struct wlr_xdg_popup *popup = data;
	struct kx_popup_configure_task *task = calloc(1, sizeof(*task));
	if (task == NULL) {
		return;
	}
	task->xdg_surface = popup->base;
	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	task->idle = wl_event_loop_add_idle(loop, send_popup_configure, task);
	if (task->idle == NULL) {
		free(task);
	}
}

static void handle_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *toplevel = data;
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

	if (xsurface->override_redirect) {
		/* 菜单、提示框直接进入场景，不参与标签管理 */
		if (xsurface->surface != NULL) {
			struct wlr_scene_tree *tree = wlr_scene_subsurface_tree_create(
				server->overlay_tree, xsurface->surface);
			wlr_scene_node_set_position(&tree->node, xsurface->x, xsurface->y);
		}
		return;
	}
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
	server->new_popup.notify = handle_new_popup_shell;
	wl_signal_add(&server->xdg_shell->events.new_popup,
		&server->new_popup);

	server->new_toplevel_decoration.notify = handle_new_toplevel_decoration;
	wl_signal_add(&server->decoration_manager->events.new_toplevel_decoration,
		&server->new_toplevel_decoration);

	server->new_xwayland_surface.notify = handle_new_xwayland_surface;
	wl_signal_add(&server->xwayland->events.new_surface,
		&server->new_xwayland_surface);

	server->xwayland_ready.notify = handle_xwayland_ready;
	wl_signal_add(&server->xwayland->events.ready, &server->xwayland_ready);
}
