/* layer-shell 表面：屏幕键盘与外部图层。 */
#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/layer.h"
#include "keynux/output.h"
#include "keynux/ui.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

struct kx_layer {
	struct kx_server *server;
	struct wlr_layer_surface_v1 *layer_surface;
	struct wlr_scene_layer_surface_v1 *scene;
	struct wl_listener commit;
	struct wl_listener map;
	struct wl_listener unmap;
	bool configured;
	struct wl_listener destroy;
};

static void configure_layer(struct kx_layer *layer) {
	struct kx_server *server = layer->server;
	struct wlr_output *output = layer->layer_surface->output;
	if (output == NULL) {
		output = wlr_output_layout_output_at(server->output_layout, 1, 1);
	}
	if (output == NULL) {
		return;
	}
	struct wlr_box full_area = {
		.width = output->width > 0 ? output->width : server->config.default_width,
		.height = output->height > 0 ? output->height : server->config.default_height,
	};
	struct wlr_box usable_area = full_area;
	wlr_scene_layer_surface_v1_configure(layer->scene, &full_area,
		&usable_area);
}

static void handle_layer_commit(struct wl_listener *listener, void *data) {
	struct kx_layer *layer = wl_container_of(listener, layer, commit);
	/* layer 表面在首次提交后才允许下发 configure */
	if (!layer->configured) {
		layer->configured = true;
		configure_layer(layer);
	}
}

static bool is_osk_layer(struct wlr_layer_surface_v1 *surface) {
	const char *name = surface->namespace;
	if (name == NULL || *name == '\0') {
		return false;
	}
	return strncmp(name, "wvkbd", 5) == 0 ||
		strncmp(name, "osk", 3) == 0 ||
		strstr(name, "keyboard") != NULL;
}

static bool is_ime_layer(struct wlr_layer_surface_v1 *surface) {
	const char *name = surface->namespace;
	if (name == NULL || *name == '\0') {
		return false;
	}
	return strstr(name, "fcitx") != NULL ||
		strstr(name, "ibus") != NULL ||
		strstr(name, "input-method") != NULL ||
		strstr(name, "inputmethod") != NULL ||
		strstr(name, "kimpanel") != NULL;
}

static void handle_layer_map(struct wl_listener *listener, void *data) {
	struct kx_layer *layer = wl_container_of(listener, layer, map);
	struct kx_server *server = layer->server;
	struct wlr_layer_surface_v1 *surface = layer->layer_surface;
	int height = surface->surface->current.height;
	int output_height = surface->output != NULL
		? surface->output->height : server->config.default_height;

	if (is_ime_layer(surface) && output_height > 0 &&
			height * 4 >= output_height * 3) {
		/* 输入法 layer 表面铺满输出时同样会形成黑层，隐藏显示但
		 * 保留客户端连接，候选窗由请求的弹层或小窗承载。 */
		wlr_scene_node_set_enabled(&layer->scene->tree->node, false);
		wlr_log(WLR_INFO, "输入法 layer 表面铺满输出，保持隐藏");
		return;
	}

	if (is_osk_layer(surface) && height > 100 &&
			(surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP ||
			 surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY)) {
		server->osk_height = height;
		server->osk_layer = surface;
		kx_ui_update_all(server);
	}
}

static void handle_layer_unmap(struct wl_listener *listener, void *data) {
	struct kx_layer *layer = wl_container_of(listener, layer, unmap);
	struct kx_server *server = layer->server;
	/* 屏幕键盘收起后把键盘焦点交回活动窗口 */
	if (server->osk_layer == layer->layer_surface) {
		server->osk_height = 0;
		server->osk_layer = NULL;
		kx_ui_update_all(server);
	}
	kx_server_focus_view(server, server->active);
}

static void handle_layer_destroy(struct wl_listener *listener, void *data) {
	struct kx_layer *layer = wl_container_of(listener, layer, destroy);
	wl_list_remove(&layer->commit.link);
	wl_list_remove(&layer->map.link);
	wl_list_remove(&layer->unmap.link);
	wl_list_remove(&layer->destroy.link);
	free(layer);
}

static void handle_new_layer_surface(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_layer_surface);
	struct wlr_layer_surface_v1 *surface = data;

	struct kx_layer *layer = calloc(1, sizeof(*layer));
	if (layer == NULL) {
		return;
	}
	layer->server = server;
	layer->layer_surface = surface;
	layer->scene = wlr_scene_layer_surface_v1_create(server->layer_tree,
		surface);
	if (layer->scene == NULL) {
		free(layer);
		return;
	}

	layer->commit.notify = handle_layer_commit;
	wl_signal_add(&surface->surface->events.commit, &layer->commit);
	layer->map.notify = handle_layer_map;
	wl_signal_add(&surface->surface->events.map, &layer->map);
	layer->unmap.notify = handle_layer_unmap;
	wl_signal_add(&surface->surface->events.unmap, &layer->unmap);
	layer->destroy.notify = handle_layer_destroy;
	wl_signal_add(&surface->events.destroy, &layer->destroy);
}


void kx_layer_init(struct kx_server *server) {
	server->new_layer_surface.notify = handle_new_layer_surface;
	wl_signal_add(&server->layer_shell->events.new_surface,
		&server->new_layer_surface);
}
