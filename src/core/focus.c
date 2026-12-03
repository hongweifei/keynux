/* 焦点与窗口命中：合成器层的空间查询和焦点切换。 */
#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/layout.h"
#include "keynux/output.h"
#include "keynux/ui.h"
#include "keynux/view.h"
#include "keynux/text_input.h"

#include <stdbool.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

struct kx_view *kx_server_view_at(struct kx_server *server, double lx, double ly,
		struct wlr_surface **surface, double *sx, double *sy) {
	struct kx_view *view;
	wl_list_for_each(view, &server->views, link) {
		bool tiled = view->output != NULL && view->output->width >= 1000;
		if (view->ime_window || !view->mapped || view->surface == NULL ||
				(!view->active && !tiled)) {
			continue;
		}
		double vx = lx - view->geom.x;
		double vy = ly - view->geom.y;
		if (vx < 0 || vy < 0 || vx >= view->geom.width || vy >= view->geom.height) {
			continue;
		}
		double width = view->surface->current.width;
		double height = view->surface->current.height;
		if (width <= 0 || height <= 0) {
			continue;
		}
		double local_x = vx * width / view->geom.width;
		double local_y = vy * height / view->geom.height;
		double hit_x = 0, hit_y = 0;
		struct wlr_surface *hit = wlr_surface_surface_at(view->surface,
			local_x, local_y, &hit_x, &hit_y);
		if (hit != NULL) {
			if (surface != NULL) {
				*surface = hit;
				*sx = hit_x;
				*sy = hit_y;
			}
			return view;
		}
	}
	return NULL;
}

void kx_server_focus_output(struct kx_server *server,
		struct kx_output *output) {
	if (output == NULL) {
		return;
	}
	server->focused_output = output;
	server->active = output->active;

	if (output->active != NULL) {
		kx_view_activate(output->active, true);
	} else {
		wlr_seat_keyboard_clear_focus(server->seat);
		kx_text_input_set_focus(server, NULL);
	}
	kx_ui_update_all(server);
}

void kx_server_focus_view(struct kx_server *server, struct kx_view *view) {
	if (view == NULL || view->output == NULL) {
		if (server->active != NULL) {
			kx_view_activate(server->active, false);
		}
		server->active = NULL;
		if (server->focused_output != NULL) {
			server->focused_output->active = NULL;
		}
		wlr_seat_keyboard_clear_focus(server->seat);
		kx_text_input_set_focus(server, NULL);
		kx_ui_update_all(server);
		return;
	}

	struct kx_output *output = view->output;
	struct kx_view *previous = output->active;
	if (previous == view) {
		server->focused_output = output;
		server->active = view;
		return;
	}

	if (previous != NULL) {
		kx_view_activate(previous, false);
	}
	server->focused_output = output;
	output->active = view;
	server->active = view;
	kx_view_activate(view, true);

	kx_ui_update_all(server);
	wlr_log(WLR_DEBUG, "焦点切换到 %s（%s）", view->title,
		output->primary ? "主屏" : "外接屏");
}

void kx_spawn(const char *command) {
	if (command == NULL || *command == '\0') {
		return;
	}

	pid_t pid = fork();
	if (pid < 0) {
		wlr_log_errno(WLR_ERROR, "fork 失败");
		return;
	}
	if (pid == 0) {
		setsid();
		/* 二次 fork，避免僵尸进程占用合成器的事件循环 */
		pid_t inner = fork();
		if (inner != 0) {
			_exit(inner < 0 ? 1 : 0);
		}
		unsetenv("WAYLAND_SOCKET");
		execl("/bin/sh", "sh", "-c", command, (char *)NULL);
		_exit(127);
	}
	waitpid(pid, NULL, 0);
}
