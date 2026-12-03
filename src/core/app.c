/* 合成器进程生命周期：创建后端、装配模块、启动事件循环与退出。 */
#include "keynux/app.h"
#include "keynux/config.h"
#include "keynux/core.h"
#include "keynux/device.h"
#include "keynux/focus.h"
#include "keynux/input.h"
#include "keynux/ipc.h"
#include "keynux/layout.h"
#include "keynux/layer.h"
#include "keynux/library.h"
#include "keynux/log.h"
#include "keynux/output.h"
#include "keynux/popup.h"
#include "keynux/power.h"
#include "keynux/seat.h"
#include "keynux/text_input.h"
#include "keynux/ui.h"
#include "keynux/watchdog.h"
#include "keynux/xdg.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/wayland.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/xwayland.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>

static int handle_ui_timer(void *data) {
	struct kx_server *server = data;
	kx_watchdog_tick();
	kx_ui_tick(server);
	return 0;
}

static void handle_new_output(struct wl_listener *listener, void *data) {
	struct kx_server *server = wl_container_of(listener, server, new_output);
	kx_output_add(server, data);
}

struct kx_server *kx_server_create(const char *config_path, bool headless,
		bool nested) {
	struct kx_server *server = calloc(1, sizeof(*server));
	if (server == NULL) {
		return NULL;
	}
	kx_config_init(&server->config);
	kx_device_detect(&server->device);
	kx_device_apply_config(&server->device, &server->config);
	kx_config_load(&server->config, config_path);
	char user_config[512];
	if (kx_config_user_path(user_config, sizeof(user_config)) &&
			access(user_config, R_OK) == 0) {
		kx_config_load(&server->config, user_config);
	}
	kx_config_export_keyboard(&server->config);
	kx_games_init(server->config.game_dirs, server->config.core_dir);
	kx_ui_init(server->config.font_path);
	server->headless = headless;
	server->nested = nested;
	server->layout_mode = server->config.layout_mode;
	wl_list_init(&server->views);
	wl_list_init(&server->outputs);
	wl_list_init(&server->keyboards);

	server->display = wl_display_create();
	if (server->display == NULL) {
		wlr_log(WLR_ERROR, "无法创建 Wayland 显示");
		return NULL;
	}

	if (headless) {
		server->backend = wlr_headless_backend_create(
			wl_display_get_event_loop(server->display));
	} else if (nested) {
		server->backend = wlr_wl_backend_create(
			wl_display_get_event_loop(server->display), NULL);
	} else {
		server->backend = wlr_backend_autocreate(
			wl_display_get_event_loop(server->display), &server->session);
	}
	if (server->backend == NULL) {
		wlr_log(WLR_ERROR, "无法创建后端，请检查 DRM 权限与 seatd 服务");
		return NULL;
	}

	server->renderer = wlr_renderer_autocreate(server->backend);
	if (server->renderer == NULL) {
		wlr_log(WLR_ERROR, "无法创建渲染器");
		return NULL;
	}
	wlr_renderer_init_wl_display(server->renderer, server->display);

	server->allocator = wlr_allocator_autocreate(server->backend,
		server->renderer);
	if (server->allocator == NULL) {
		wlr_log(WLR_ERROR, "无法创建缓冲区分配器");
		return NULL;
	}

	server->compositor = wlr_compositor_create(server->display, 6,
		server->renderer);
	wlr_subcompositor_create(server->display);
	wlr_data_device_manager_create(server->display);
	/* 截图协议：嵌套与真机调试都用它导出当前画面 */
	wlr_screencopy_manager_v1_create(server->display);

	server->output_layout = wlr_output_layout_create(server->display);
	server->scene = wlr_scene_create();
	server->view_tree = wlr_scene_tree_create(&server->scene->tree);
	/* 顺序即层级：窗口 → layer-shell → 输入法候选窗 → 桌面界面与提示 */
	server->layer_tree = wlr_scene_tree_create(&server->scene->tree);
	server->ime_tree = wlr_scene_tree_create(&server->scene->tree);
	server->overlay_tree = wlr_scene_tree_create(&server->scene->tree);
	server->scene_layout = wlr_scene_attach_output_layout(server->scene,
		server->output_layout);

	server->xdg_shell = wlr_xdg_shell_create(server->display, 5);
	/* 声明由合成器负责窗口装饰，客户端因此不再绘制自带的标题栏 */
	server->decoration_manager =
		wlr_xdg_decoration_manager_v1_create(server->display);
	server->layer_shell = wlr_layer_shell_v1_create(server->display, 4);
	server->viewporter = wlr_viewporter_create(server->display);

	server->seat = wlr_seat_create(server->display, "seat0");
	server->text_input = kx_text_input_create(server);
	if (server->text_input == NULL) {
		wlr_log(WLR_ERROR, "输入法桥接初始化失败，中文输入不可用");
	}

	server->cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(server->cursor, server->output_layout);
	server->cursor_mgr = wlr_xcursor_manager_create(NULL, 24);
	wlr_xcursor_manager_load(server->cursor_mgr, 1);
	wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "left_ptr");

	server->xwayland = wlr_xwayland_create(server->display,
		server->compositor, true);

	server->power = kx_power_create(server);
	server->input = kx_input_create(server);
	server->ipc = kx_ipc_create(server);
	kx_layout_init(server);
	kx_seat_init(server);
	kx_xdg_init(server);
	kx_popup_init(server);
	kx_layer_init(server);
	server->ui_timer = wl_event_loop_add_timer(
		wl_display_get_event_loop(server->display), handle_ui_timer, server);
	if (server->ui_timer != NULL) {
		wl_event_source_timer_update(server->ui_timer, 16);
	}

	server->new_output.notify = handle_new_output;
	wl_signal_add(&server->backend->events.new_output, &server->new_output);

	if (headless) {
		wlr_headless_add_output(server->backend, 640, 480);
		/* 自动化验证外接屏：KEYNUX_HEADLESS_SECOND=1280x720 */
		const char *second = getenv("KEYNUX_HEADLESS_SECOND");
		if (second != NULL) {
			int width = 0, height = 0;
			if (sscanf(second, "%dx%d", &width, &height) == 2 &&
					width > 0 && height > 0) {
				wlr_headless_add_output(server->backend, width, height);
			}
		}
	}

	kx_seat_update_capabilities(server);
	return server;
}

bool kx_server_run(struct kx_server *server) {
	const char *socket = wl_display_add_socket_auto(server->display);
	if (socket == NULL) {
		wlr_log(WLR_ERROR, "无法创建 Wayland 套接字");
		return false;
	}
	setenv("WAYLAND_DISPLAY", socket, 1);
	wlr_log(WLR_INFO, "Wayland 套接字 %s", socket);

	if (!wlr_backend_start(server->backend)) {
		wlr_log(WLR_ERROR, "后端未能启动");
		wl_display_destroy(server->display);
		return false;
	}

	/* 嵌套模式下输出由合成器主动创建，尺寸在输出接入时固定为 640x480 */
	if (server->nested) {
		if (wlr_wl_output_create(server->backend) == NULL) {
			wlr_log(WLR_ERROR, "无法创建嵌套输出");
		}
	}

	wlr_log(WLR_INFO, "Keynux 合成器已启动");
	if (server->config.ime_command != NULL &&
			*server->config.ime_command != '\0') {
		wlr_log(WLR_INFO, "启动输入法：%s", server->config.ime_command);
		kx_spawn(server->config.ime_command);
	}
	wl_display_run(server->display);
	return true;
}

void kx_server_terminate(struct kx_server *server) {
	if (server->shutting_down) {
		return;
	}
	server->shutting_down = true;
	kx_input_hide_osk(server->input);
	wl_display_terminate(server->display);
}
