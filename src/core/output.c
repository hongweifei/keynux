#include "keynux/core.h"
#include "keynux/layout.h"

#include "keynux/ui.h"
#include "keynux/output.h"
#include "keynux/view.h"
#include "keynux/watchdog.h"

#include <wlr/backend/wayland.h>

#include <stdlib.h>
#include <time.h>

#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

struct kx_output *kx_output_from_wlr(struct wlr_output *output) {
	return output != NULL ? output->data : NULL;
}

struct kx_output *kx_output_at(struct kx_server *server, double lx, double ly) {
	struct kx_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		if (lx >= output->x && lx < output->x + output->width &&
				ly >= output->y && ly < output->y + output->height) {
			return output;
		}
	}
	return NULL;
}

int kx_output_view_index(struct kx_output *output, struct kx_view *view) {
	int index = 0;
	struct kx_view *item;
	wl_list_for_each(item, &output->views, output_link) {
		if (item == view) {
			return index;
		}
		index++;
	}
	return -1;
}

struct kx_view *kx_output_view_at_index(struct kx_output *output, int index) {
	int current = 0;
	struct kx_view *item;
	wl_list_for_each(item, &output->views, output_link) {
		if (current == index) {
			return item;
		}
		current++;
	}
	return NULL;
}

static uint64_t monotonic_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static void handle_output_frame(struct wl_listener *listener, void *data) {
	struct kx_output *output = wl_container_of(listener, output, frame);
	struct wlr_scene_output *scene_output = output->scene_output;
	if (scene_output == NULL) {
		return;
	}

	if (!wlr_scene_output_commit(scene_output, NULL)) {
		uint64_t now = monotonic_ms();
		if (output->last_commit_error_ms == 0 ||
				now - output->last_commit_error_ms >= 1000) {
			wlr_log(WLR_ERROR, "输出 %s 提交帧失败",
				output->output->name);
			output->last_commit_error_ms = now;
		}
		kx_watchdog_commit(false);
		return;
	}
	if (output->last_commit_error_ms != 0) {
		wlr_log(WLR_INFO, "输出 %s 帧提交恢复", output->output->name);
		output->last_commit_error_ms = 0;
	}
	kx_watchdog_commit(true);

	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(scene_output, &now);
}

static void move_views_to(struct kx_output *from, struct kx_output *to) {
	struct kx_view *view;
	struct kx_view *tmp;
	wl_list_for_each_safe(view, tmp, &from->views, output_link) {
		wl_list_remove(&view->output_link);
		from->view_count--;
		view->output = to;
		if (to != NULL) {
			wl_list_insert(to->views.prev, &view->output_link);
			view->output_linked = true;
			to->view_count++;
		} else {
			view->output_linked = false;
		}
	}
}

static void handle_output_destroy(struct wl_listener *listener, void *data) {
	struct kx_output *output = wl_container_of(listener, output, destroy);
	struct kx_server *server = output->server;

	wl_list_remove(&output->frame.link);
	wl_list_remove(&output->destroy.link);

	struct kx_output *fallback = NULL;
	struct kx_output *item;
	wl_list_for_each(item, &server->outputs, link) {
		if (item != output) {
			fallback = item;
			break;
		}
	}
	move_views_to(output, fallback);

	if (server->focused_output == output) {
		server->focused_output = fallback;
		server->active = fallback != NULL ? fallback->active : NULL;
	}
	if (server->primary_output == output) {
		server->primary_output = fallback;
		server->primary_scene_output = fallback != NULL
			? fallback->scene_output : NULL;
		if (fallback != NULL) {
			fallback->primary = true;
		}
	}

	kx_ui_destroy(output->ui);
	output->ui = NULL;
	wl_list_remove(&output->link);
	free(output);

	kx_layout_relayout(server);
	kx_ui_update_all(server);
}

void kx_output_add(struct kx_server *server, struct wlr_output *output) {
	wlr_log(WLR_INFO, "接入输出 %s (%dx%d)", output->name,
		output->width, output->height);

	if (!wlr_output_init_render(output, server->allocator, server->renderer)) {
		wlr_log(WLR_ERROR, "输出 %s 的渲染初始化失败", output->name);
		return;
	}

	if (server->nested && wlr_output_is_wl(output)) {
		wlr_wl_output_set_title(output, "Keynux");
		wlr_wl_output_set_app_id(output, "keynux");
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	struct wlr_output_mode *mode = wlr_output_preferred_mode(output);
	if (server->nested) {
		/* 嵌套输出由父合成器承载，这里固定为目标机型分辨率 */
		wlr_output_state_set_custom_mode(&state,
			server->config.default_width, server->config.default_height, 0);
	} else if (mode != NULL) {
		wlr_output_state_set_mode(&state, mode);
	}
	if (!wlr_output_commit_state(output, &state)) {
		wlr_log(WLR_ERROR, "输出 %s 初始化失败", output->name);
		wlr_output_state_finish(&state);
		return;
	}
	wlr_output_state_finish(&state);

	struct kx_output *kx_output = calloc(1, sizeof(*kx_output));
	if (kx_output == NULL) {
		return;
	}
	kx_output->server = server;
	kx_output->output = output;
	kx_output->enabled = true;
	wl_list_init(&kx_output->views);

	struct wlr_output_layout_output *layout_output =
		wlr_output_layout_add_auto(server->output_layout, output);
	if (layout_output == NULL) {
		wlr_log(WLR_ERROR, "输出 %s 无法加入输出布局", output->name);
		free(kx_output);
		return;
	}
	kx_output->scene_output = wlr_scene_output_create(server->scene, output);
	if (kx_output->scene_output == NULL) {
		wlr_log(WLR_ERROR, "输出 %s 无法创建场景输出", output->name);
		wlr_output_layout_remove(server->output_layout, output);
		free(kx_output);
		return;
	}
	if (server->primary_scene_output == NULL) {
		server->primary_scene_output = kx_output->scene_output;
	}
	wlr_scene_output_layout_add_output(server->scene_layout, layout_output,
		kx_output->scene_output);

	struct wlr_box box = {0};
	wlr_output_layout_get_box(server->output_layout, output, &box);
	kx_output->x = box.x;
	kx_output->y = box.y;
	kx_output->width = box.width > 0 ? box.width : output->width;
	kx_output->height = box.height > 0 ? box.height : output->height;
	kx_output->primary = server->primary_output == NULL;

	wl_list_insert(server->outputs.prev, &kx_output->link);
	if (kx_output->primary) {
		server->primary_output = kx_output;
	}
	if (server->focused_output == NULL) {
		server->focused_output = kx_output;
	}

	kx_output->frame.notify = handle_output_frame;
	wl_signal_add(&output->events.frame, &kx_output->frame);
	kx_output->destroy.notify = handle_output_destroy;
	wl_signal_add(&output->events.destroy, &kx_output->destroy);

	output->data = kx_output;

	kx_output->ui = kx_ui_create(server, kx_output);
	if (kx_output->ui == NULL) {
		wlr_log(WLR_ERROR, "输出 %s 的界面层创建失败", output->name);
	}
	if (kx_output->primary) {
		/* 主屏默认聚焦 */
	} else if (getenv("KEYNUX_FOCUS_SECOND") != NULL) {
		server->focused_output = kx_output;
	}

	kx_layout_relayout(server);
	kx_ui_update_all(server);
	wlr_log(WLR_INFO, "输出 %s 工作区就绪：%dx%d @ %d,%d%s", output->name,
		kx_output->width, kx_output->height, kx_output->x, kx_output->y,
		kx_output->primary ? "（主屏）" : "");
}
