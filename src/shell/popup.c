/* XDG 弹层：每个 xdg_popup 一个场景子树，父级决定坐标空间。
 *
 * wlroots 的 wlr_scene_xdg_surface_create() 会根据 popup 的窗口几何更新
 * 子树位置，因此这里只负责选父树、约束到输出和下发 configure。 */
#include "keynux/core.h"
#include "keynux/output.h"
#include "keynux/popup.h"
#include "keynux/view.h"

#include <stdbool.h>
#include <stdlib.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/box.h>
#include <wlr/util/log.h>

struct kx_popup {
	struct kx_server *server;
	struct wlr_xdg_popup *popup;
	struct wlr_scene_tree *tree;
	bool constrained;
	bool configured;

	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener reposition;
	struct wl_listener tree_destroy;
};

static struct kx_view *view_from_surface_chain(struct wlr_surface *surface) {
	struct wlr_xdg_surface *xdg =
		wlr_xdg_surface_try_from_wlr_surface(surface);
	for (int depth = 0; xdg != NULL && depth < 32; depth++) {
		if (xdg->role == WLR_XDG_SURFACE_ROLE_TOPLEVEL) {
			struct kx_view *view = xdg->data;
			return view != NULL ? view : NULL;
		}
		if (xdg->role != WLR_XDG_SURFACE_ROLE_POPUP ||
				xdg->popup == NULL || xdg->popup->parent == NULL) {
			break;
		}
		xdg = wlr_xdg_surface_try_from_wlr_surface(xdg->popup->parent);
	}
	return NULL;
}

static struct kx_view *view_for_surface(struct kx_server *server,
		struct wlr_surface *surface) {
	if (surface == NULL) {
		return NULL;
	}
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct kx_view *view = view_from_surface_chain(root);
	if (view != NULL) {
		return view;
	}
	wl_list_for_each(view, &server->views, link) {
		if (view->surface != NULL &&
				wlr_surface_get_root_surface(view->surface) == root) {
			return view;
		}
	}
	return NULL;
}

static struct wlr_scene_tree *parent_tree(struct kx_server *server,
		struct wlr_xdg_popup *popup) {
	struct wlr_xdg_surface *parent =
		popup->parent != NULL
			? wlr_xdg_surface_try_from_wlr_surface(popup->parent) : NULL;
	if (parent == NULL) {
		return server->overlay_tree;
	}
	if (parent->role == WLR_XDG_SURFACE_ROLE_POPUP) {
		struct kx_popup *owner = parent->data;
		return owner != NULL && owner->tree != NULL
			? owner->tree : server->overlay_tree;
	}
	struct kx_view *view = parent->data;
	return view != NULL ? view->tree : server->overlay_tree;
}

static void unconstrain(struct kx_popup *popup) {
	struct kx_view *view = view_for_surface(popup->server, popup->popup->parent);
	if (view == NULL || view->output == NULL) {
		return;
	}
	struct kx_output *output = view->output;
	struct wlr_box box = {
		.x = output->x - view->geom.x,
		.y = output->y - view->geom.y,
		.width = output->width,
		.height = output->height,
	};
	wlr_xdg_popup_unconstrain_from_box(popup->popup, &box);
}

static void schedule_configure(struct kx_popup *popup) {
	if (popup->popup->base->initialized) {
		wlr_xdg_surface_schedule_configure(popup->popup->base);
		popup->configured = true;
	}
}

static void configure_once(struct kx_popup *popup) {
	if (popup->configured) {
		return;
	}
	if (!popup->constrained) {
		unconstrain(popup);
		popup->constrained = true;
	}
	schedule_configure(popup);
}

static void handle_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_popup *popup = wl_container_of(listener, popup, commit);
	configure_once(popup);
}

static void handle_reposition(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_popup *popup = wl_container_of(listener, popup, reposition);
	unconstrain(popup);
	popup->constrained = true;
	schedule_configure(popup);
}

static void handle_tree_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_popup *popup = wl_container_of(listener, popup, tree_destroy);
	wl_list_remove(&popup->tree_destroy.link);
	wl_list_init(&popup->tree_destroy.link);
	popup->tree = NULL;
}

static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	wl_list_remove(&popup->reposition.link);
	if (popup->tree != NULL) {
		wl_list_remove(&popup->tree_destroy.link);
		wlr_scene_node_destroy(&popup->tree->node);
	}
	free(popup);
}

static void handle_new_popup(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_popup);
	struct wlr_xdg_popup *xdg_popup = data;
	struct kx_popup *popup = calloc(1, sizeof(*popup));
	if (popup == NULL) {
		return;
	}
	popup->server = server;
	popup->popup = xdg_popup;
	popup->tree = wlr_scene_xdg_surface_create(
		parent_tree(server, xdg_popup), xdg_popup->base);
	if (popup->tree == NULL) {
		free(popup);
		return;
	}
	xdg_popup->base->data = popup;

	popup->commit.notify = handle_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
	popup->destroy.notify = handle_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
	popup->reposition.notify = handle_reposition;
	wl_signal_add(&xdg_popup->events.reposition, &popup->reposition);
	popup->tree_destroy.notify = handle_tree_destroy;
	wl_signal_add(&popup->tree->node.events.destroy, &popup->tree_destroy);
}

void kx_popup_init(struct kx_server *server) {
	server->new_popup.notify = handle_new_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup,
		&server->new_popup);
}
