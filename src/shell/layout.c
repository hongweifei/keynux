#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/layout.h"

#include "keynux/game.h"
#include "keynux/ui.h"
#include "keynux/output.h"
#include "keynux/view.h"

#include <stdlib.h>

#include <wlr/util/log.h>

void kx_layout_init(struct kx_server *server) {
	server->active = NULL;
	server->view_count = 0;
}

static int view_position(struct kx_view *view) {
	struct kx_output *output = view->output;
	if (output == NULL || !view->output_linked) {
		return -1;
	}
	return kx_output_view_index(output, view);
}

int kx_layout_tab_index(struct kx_server *server, struct kx_view *view) {
	(void)server;
	int index = view_position(view);
	return index < 0 ? 0 : index;
}

static struct kx_view *focused_view_at_index(struct kx_server *server,
		int index) {
	if (server->focused_output == NULL) {
		return NULL;
	}
	return kx_output_view_at_index(server->focused_output, index);
}

void kx_layout_add_view(struct kx_server *server, struct kx_view *view) {
	struct kx_output *output = server->focused_output != NULL
		? server->focused_output : server->primary_output;
	if (output == NULL) {
		wlr_log(WLR_ERROR, "输出列表为空，窗口保持未布局状态");
		return;
	}

	view->output = output;
	wl_list_insert(output->views.prev, &view->output_link);
	view->output_linked = true;
	output->view_count++;

	/* 新窗口追加到全局列表尾部，启动器与状态查询按打开顺序遍历 */
	wl_list_insert(server->views.prev, &view->link);
	view->linked = true;
	server->view_count++;

	if (server->layout_mode == KX_LAYOUT_KIOSK) {
		struct kx_view *other;
		struct kx_view *tmp;
		wl_list_for_each_safe(other, tmp, &output->views, output_link) {
			if (other != view) {
				kx_view_close(other);
			}
		}
	}

	kx_view_apply_geometry(view);
	output->active = NULL;
	kx_layout_relayout(server);
	kx_server_focus_view(server, view);
	if (view->fullscreen) {
		kx_game_enter(server, view);
	}
}

void kx_layout_remove_view(struct kx_server *server, struct kx_view *view) {
	if (!view->linked) {
		return;
	}
	if (server->game_view == view) {
		kx_game_exit(server);
	}

	struct kx_output *output = view->output;
	bool was_active = output != NULL && output->active == view;
	int position = view_position(view);

	wl_list_remove(&view->link);
	view->linked = false;
	server->view_count--;

	if (view->output_linked) {
		wl_list_remove(&view->output_link);
		view->output_linked = false;
		if (output != NULL) {
			output->view_count--;
		}
	}

	if (was_active) {
		output->active = NULL;
	}
	if (server->active == view) {
		server->active = NULL;
	}

	kx_layout_relayout(server);
	kx_ui_update_all(server);

	if (!was_active || output == NULL) {
		return;
	}

	struct kx_view *candidate = kx_output_view_at_index(output, position);
	if (candidate == NULL && output->view_count > 0) {
		candidate = kx_output_view_at_index(output, output->view_count - 1);
	}
	kx_server_focus_view(server, candidate);
}

void kx_layout_focus_next(struct kx_server *server, int direction) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->view_count == 0) {
		return;
	}
	int count = output->view_count;
	int index = output->active != NULL
		? kx_output_view_index(output, output->active) : 0;
	if (index < 0) {
		index = 0;
	}
	index = (index + direction + count) % count;

	struct kx_view *target = kx_output_view_at_index(output, index);
	if (target != NULL) {
		kx_server_focus_view(server, target);
	}
}

void kx_layout_focus_index(struct kx_server *server, int index) {
	struct kx_view *target = focused_view_at_index(server, index);
	if (target != NULL) {
		kx_server_focus_view(server, target);
	}
}

void kx_layout_close_active(struct kx_server *server) {
	if (server->active != NULL) {
		kx_view_close(server->active);
	}
}

void kx_layout_set_mode(struct kx_server *server, enum kx_layout_mode mode) {
	server->layout_mode = mode;
	server->config.layout_mode = mode;
	wlr_log(WLR_INFO, "布局模式切换为 %s",
		mode == KX_LAYOUT_KIOSK ? "kiosk" : "tabbed");
	kx_layout_relayout(server);
}

int kx_layout_bar_height_for(struct kx_output *output) {
	(void)output;
	/* 顶栏常驻：首页、启动器与窗口共用同一条输出级界面。 */
	return KX_BAR_HEIGHT;
}

int kx_layout_bar_height(struct kx_server *server) {
	(void)server;
	return KX_BAR_HEIGHT;
}

void kx_layout_relayout(struct kx_server *server) {
	struct kx_view *view;
	wl_list_for_each(view, &server->views, link) {
		kx_view_apply_geometry(view);
	}
	kx_ui_update_all(server);
}
