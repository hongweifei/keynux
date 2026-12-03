/* 输入焦点：指针命中、光标运动、键盘焦点与手柄事件接入。
 *
 * 本文件只负责 Wayland seat 层；手柄设备管理与组合键语义在 input/ 中。 */
#include "keynux/core.h"
#include "keynux/config.h"
#include "keynux/focus.h"
#include "keynux/layout.h"
#include "keynux/input.h"
#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/seat.h"
#include "keynux/text_input.h"
#include "keynux/ui.h"
#include "keynux/view.h"

#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/backend.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

struct kx_keyboard {
	struct wl_list link;
	struct kx_server *server;
	struct wlr_keyboard *wlr_keyboard;
	uint32_t consumed_keycode;
	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

void kx_seat_update_capabilities(struct kx_server *server) {
	uint32_t caps = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_TOUCH;
	if (!wl_list_empty(&server->keyboards)) {
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	}
	wlr_seat_set_capabilities(server->seat, caps);
}

/* 指针命中测试：自行换算缩放，保证缩放模式下的点击位置正确 */

static struct wlr_surface *scene_surface_at(struct kx_server *server,
		double lx, double ly, double *sx, double *sy) {
	double nx = 0, ny = 0;
	struct wlr_scene_node *node = wlr_scene_node_at(
		&server->scene->tree.node, lx, ly, &nx, &ny);
	if (node == NULL || node->type != WLR_SCENE_NODE_BUFFER) {
		return NULL;
	}
	int node_x = 0, node_y = 0;
	wlr_scene_node_coords(node, &node_x, &node_y);
	struct wlr_scene_buffer *buffer = wlr_scene_buffer_from_node(node);
	struct wlr_scene_surface *scene_surface =
		wlr_scene_surface_try_from_buffer(buffer);
	if (scene_surface == NULL) {
		return NULL;
	}
	if (sx != NULL) {
		*sx = lx - node_x;
	}
	if (sy != NULL) {
		*sy = ly - node_y;
	}
	return scene_surface->surface;
}

static struct kx_view *view_for_surface(struct kx_server *server,
		struct wlr_surface *surface) {
	struct wlr_surface *root = wlr_surface_get_root_surface(surface);
	struct kx_view *view;
	wl_list_for_each(view, &server->views, link) {
		if (view->surface != NULL &&
				wlr_surface_get_root_surface(view->surface) == root) {
			return view;
		}
	}
	return NULL;
}

static void process_cursor_motion(struct kx_server *server,
		bool pointer_passthrough) {
	double lx = server->cursor->x;
	double ly = server->cursor->y;
	struct kx_output *hover = kx_output_at(server, lx, ly);
	if (hover != NULL && hover != server->focused_output) {
		kx_server_focus_output(server, hover);
	}
	double sx = 0, sy = 0;
	struct wlr_surface *surface = NULL;
	struct kx_view *view = kx_server_view_at(server, lx, ly, &surface, &sx, &sy);

	if (pointer_passthrough && server->osk_layer != NULL &&
			server->osk_height > 0) {
		struct wlr_box box;
		wlr_output_layout_get_box(server->output_layout, NULL, &box);
		double top = box.height - server->osk_height;
		if (ly >= top) {
			kx_input_pointer_region(server->input, false);
			snprintf(server->last_hit, sizeof(server->last_hit), "osk");
			server->last_hit_x = (int)lx;
			server->last_hit_y = (int)(ly - top);
			wlr_seat_pointer_notify_enter(server->seat,
				server->osk_layer->surface, lx, ly - top);
			wlr_seat_pointer_notify_motion(server->seat, 0,
				lx, ly - top);
			wlr_seat_pointer_notify_frame(server->seat);
			return;
		}
	}
	if (pointer_passthrough) {
		/* 命中测试以场景树最上层为准，屏幕键盘这类 layer-shell
		 * 表面位于窗口之上，必须先于窗口判断。 */
		double layer_x = 0, layer_y = 0;
		struct wlr_surface *top_surface = scene_surface_at(server,
			lx, ly, &layer_x, &layer_y);
		if (top_surface != NULL &&
				view_for_surface(server, top_surface) == NULL &&
				wlr_surface_point_accepts_input(top_surface,
					layer_x, layer_y)) {
			kx_input_pointer_region(server->input, false);
			snprintf(server->last_hit, sizeof(server->last_hit), "layer");
			server->last_hit_x = (int)layer_x;
			server->last_hit_y = (int)layer_y;
			wlr_seat_pointer_notify_enter(server->seat, top_surface,
				layer_x, layer_y);
			wlr_seat_pointer_notify_motion(server->seat, 0,
				layer_x, layer_y);
			wlr_seat_pointer_notify_frame(server->seat);
			return;
		}
	}

	if (view != NULL && surface != NULL && pointer_passthrough) {
		/* 进入另一个客户端时恢复默认光标；该客户端随后可再次请求隐藏。 */
		struct wlr_surface *focused =
			server->seat->pointer_state.focused_surface;
		if (focused == NULL ||
				wlr_surface_get_root_surface(focused) !=
					wlr_surface_get_root_surface(surface)) {
			kx_input_pointer_region(server->input, false);
		}
		kx_input_pointer_region(server->input, true);
		snprintf(server->last_hit, sizeof(server->last_hit), "view");
		server->last_hit_x = (int)sx;
		server->last_hit_y = (int)sy;
		if (server->active != view) {
			kx_server_focus_view(server, view);
		}
		wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
		wlr_seat_pointer_notify_motion(server->seat, 0, sx, sy);
		wlr_seat_pointer_notify_frame(server->seat);
		return;
	}

	kx_input_pointer_region(server->input, false);
	snprintf(server->last_hit, sizeof(server->last_hit), "none");
	server->last_hit_x = (int)lx;
	server->last_hit_y = (int)ly;
	wlr_seat_pointer_clear_focus(server->seat);
}

/* 虚拟指针移动后由输入模块调用，重新做命中测试并投递事件 */
void kx_server_pointer_motion(struct kx_server *server) {
	process_cursor_motion(server, server->game_mode ||
		kx_input_pointer_mode(server->input));
}

static bool start_drag(struct kx_server *server, double lx, double ly) {
	struct kx_view *view = server->active;
	if (view == NULL || view->output == NULL || !view->mapped) {
		return false;
	}
	struct wlr_box g = view->geom;
	if (lx < g.x || ly < g.y || lx >= g.x + g.width ||
			ly >= g.y + g.height) {
		return false;
	}
	/* 顶部 18px 拖动窗口，右下角 18px 缩放；其余位置交给应用 */
	int mode = 0;
	if (lx >= g.x + g.width - 18 && ly >= g.y + g.height - 18) {
		mode = 2;
	} else if (ly <= g.y + 18) {
		mode = 1;
	}
	if (mode == 0) {
		return false;
	}

	view->floating = true;
	view->float_geom = g;
	server->drag_view = view;
	server->drag_mode = mode;
	server->drag_start_x = (int)lx;
	server->drag_start_y = (int)ly;
	server->drag_geom_x = g.x;
	server->drag_geom_y = g.y;
	server->drag_geom_w = g.width;
	server->drag_geom_h = g.height;
	return true;
}

static void update_drag(struct kx_server *server) {
	struct kx_view *view = server->drag_view;
	if (view == NULL || view->output == NULL) {
		return;
	}
	struct kx_output *output = view->output;
	int dx = (int)server->cursor->x - server->drag_start_x;
	int dy = (int)server->cursor->y - server->drag_start_y;
	struct wlr_box g = view->float_geom;
	int min_x = output->x;
	int min_y = output->y + kx_layout_bar_height_for(output);
	int max_x = output->x + output->width;
	int max_y = output->y + output->height;

	if (server->drag_mode == 2) {
		g.width = server->drag_geom_w + dx;
		g.height = server->drag_geom_h + dy;
		if (g.width < 240) g.width = 240;
		if (g.height < 160) g.height = 160;
		if (g.x + g.width > max_x - 6) g.width = max_x - 6 - g.x;
		if (g.y + g.height > max_y - 6) g.height = max_y - 6 - g.y;
	} else {
		g.x = server->drag_geom_x + dx;
		g.y = server->drag_geom_y + dy;
		if (g.x < min_x) g.x = min_x;
		if (g.y < min_y) g.y = min_y;
		if (g.x + g.width > max_x) g.x = max_x - g.width;
		if (g.y + g.height > max_y) g.y = max_y - g.height;
	}
	view->float_geom = g;
	kx_view_apply_geometry(view);
	kx_ui_update_all(server);
}

static void handle_cursor_motion(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	kx_input_mouse_activity(server->input);
	wlr_cursor_move(server->cursor, &event->pointer->base,
		event->delta_x, event->delta_y);
	if (server->drag_view != NULL) {
		update_drag(server);
		return;
	}
	/* 真实鼠标始终可用；手柄指针模式只影响手柄虚拟移动 */
	process_cursor_motion(server, true);
}

static void handle_cursor_motion_absolute(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	kx_input_mouse_activity(server->input);
	wlr_cursor_warp_absolute(server->cursor, &event->pointer->base,
		event->x, event->y);
	if (server->drag_view != NULL) {
		update_drag(server);
		return;
	}
	process_cursor_motion(server, true);
}

static void handle_cursor_button(struct wl_listener *listener, void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *event = data;

	kx_input_mouse_activity(server->input);

	/* 游戏直通：鼠标按键直接交给游戏，不触发界面、拖动或缩放 */
	if (server->game_mode) {
		wlr_seat_pointer_notify_button(server->seat, event->time_msec,
			event->button, event->state);
		return;
	}

	if (event->button == BTN_LEFT) {
		bool pressed = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
		if (kx_ui_pointer_button(server, pressed)) {
			kx_input_pointer_region(server->input, false);
			kx_ui_tick(server);
			return;
		}
	}

	if (event->button == BTN_LEFT && event->state ==
			WL_POINTER_BUTTON_STATE_PRESSED &&
			strcmp(server->last_hit, "osk") != 0 &&
			start_drag(server, server->cursor->x, server->cursor->y)) {
		return;
	}
	if (event->button == BTN_LEFT && event->state ==
			WL_POINTER_BUTTON_STATE_RELEASED && server->drag_view != NULL) {
		server->drag_view = NULL;
		server->drag_mode = 0;
		return;
	}

	/* 屏幕键盘同时按触摸处理：wvkbd 的按键路径对触摸最稳定 */
	if (server->osk_layer != NULL &&
			strcmp(server->last_hit, "osk") == 0 &&
			event->button == BTN_LEFT &&
			event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		uint32_t time = event->time_msec;
		uint32_t id = wlr_seat_touch_notify_down(server->seat,
			server->osk_layer->surface, time, 0,
			server->last_hit_x, server->last_hit_y);
		wlr_seat_touch_notify_up(server->seat, time, (int32_t)id);
		wlr_seat_touch_notify_frame(server->seat);
		return;
	}
	wlr_seat_pointer_notify_button(server->seat, event->time_msec,
		event->button, event->state);
}

static void handle_cursor_axis(struct wl_listener *listener, void *data) {
	struct kx_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	kx_input_mouse_activity(server->input);
	/* 合成器界面优先接管滚轮；触控板的高频小增量按 60 ms 节流。 */
	if (kx_ui_pointer_contains(server, server->cursor->x,
			server->cursor->y)) {
		kx_input_pointer_region(server->input, false);
		double delta = event->delta != 0.0 ? event->delta :
			(double)event->delta_discrete;
		uint32_t elapsed = event->time_msec -
			server->input->last_scroll_ms;
		if (delta != 0.0 && elapsed >= 60) {
			enum kx_btn button;
			if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL) {
				button = delta > 0 ? KX_BTN_DOWN : KX_BTN_UP;
			} else {
				button = delta > 0 ? KX_BTN_RIGHT : KX_BTN_LEFT;
			}
			server->input->last_scroll_ms = event->time_msec;
			kx_ui_handle_button(server, button, true);
			kx_ui_handle_button(server, button, false);
			kx_ui_tick(server);
		}
		return;
	}
	wlr_seat_pointer_notify_axis(server->seat, event->time_msec,
		event->orientation, event->delta, event->delta_discrete,
		event->source, event->relative_direction);
}

static void handle_cursor_frame(struct wl_listener *listener, void *data) {
	struct kx_server *server = wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}

static void handle_request_set_cursor(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, request_set_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;

	if (!kx_input_pointer_mode(server->input)) {
		server->input->cursor_hidden = event->surface == NULL;
		if (event->surface != NULL) {
			wlr_cursor_set_surface(server->cursor, event->surface,
				event->hotspot_x, event->hotspot_y);
		} else {
			/* 客户端隐藏光标时保持隐藏，交给应用全屏画面 */
			wlr_cursor_set_surface(server->cursor, NULL, 0, 0);
		}
	}
	if (server->active != NULL) {
		server->active->wants_pointer = event->surface != NULL;
	}
}

static void handle_request_set_selection(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(server->seat, event->source, event->serial);
}

static bool handle_volume_key(struct kx_server *server, xkb_keysym_t sym) {
	const char *delta = NULL;
	switch (sym) {
	case XKB_KEY_XF86AudioRaiseVolume:
		delta = "5%+";
		break;
	case XKB_KEY_XF86AudioLowerVolume:
		delta = "5%-";
		break;
	case XKB_KEY_XF86AudioMute:
		delta = "toggle";
		break;
	default:
		return false;
	}

	char command[160];
	snprintf(command, sizeof(command),
		"wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ %s", delta);
	kx_spawn(command);
	kx_ui_toast(server, delta[0] == 't' ? "静音状态切换" :
		(delta[0] == '5' && delta[1] == '%' && delta[2] == '+' ?
			"音量提高 5%" : "音量降低 5%"));
	return true;
}

static bool modifier_active(struct wlr_keyboard *keyboard, const char *name) {
	return xkb_state_mod_name_is_active(keyboard->xkb_state, name,
		XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool handle_desktop_shortcut(struct kx_server *server,
		struct wlr_keyboard *keyboard, struct wlr_keyboard_key_event *event,
		const xkb_keysym_t *syms, int count) {
	if (event->state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		return false;
	}
	bool alt = modifier_active(keyboard, XKB_MOD_NAME_ALT);
	bool logo = modifier_active(keyboard, XKB_MOD_NAME_LOGO);
	if (!alt && !logo) {
		return false;
	}
	bool ui_capture = kx_ui_captures_keyboard(server);

	for (int i = 0; i < count; i++) {
		xkb_keysym_t sym = syms[i];
		/* 桌面覆盖层接管键盘时只保留 Super+Space 退出入口，
		 * 避免快捷键作用到被遮挡的应用。 */
		if (ui_capture) {
			if (logo && sym == XKB_KEY_space) {
				kx_ui_launcher_toggle(server);
				return true;
			}
			continue;
		}
		if (alt && (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab)) {
			bool reverse = modifier_active(keyboard, XKB_MOD_NAME_SHIFT);
			kx_layout_focus_next(server, reverse ? -1 : 1);
			kx_ui_toast(server, reverse ? "切换到上一标签" : "切换到下一标签");
			return true;
		}
		if (alt && sym == XKB_KEY_F4) {
			if (server->active != NULL) {
				kx_layout_close_active(server);
				kx_ui_toast(server, "关闭窗口");
				return true;
			}
			return false;
		}
		if (!logo) {
			continue;
		}
		if (sym == XKB_KEY_space) {
			kx_ui_launcher_toggle(server);
			return true;
		}
		if (sym == XKB_KEY_q) {
			if (server->active != NULL) {
				kx_layout_close_active(server);
				kx_ui_toast(server, "关闭窗口");
				return true;
			}
			return false;
		}
		if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
			kx_spawn(server->config.terminal);
			kx_ui_toast(server, "打开终端");
			return true;
		}
	}
	return false;
}

static bool ui_key_for_sym(xkb_keysym_t sym, enum kx_btn *button) {
	switch (sym) {
	case XKB_KEY_Left:
		*button = KX_BTN_LEFT;
		return true;
	case XKB_KEY_y:
	case XKB_KEY_F1:
		*button = KX_BTN_Y;
		return true;
	case XKB_KEY_Right:
		*button = KX_BTN_RIGHT;
		return true;
	case XKB_KEY_Up:
		*button = KX_BTN_UP;
		return true;
	case XKB_KEY_Down:
		*button = KX_BTN_DOWN;
		return true;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
	case XKB_KEY_space:
		*button = KX_BTN_A;
		return true;
	case XKB_KEY_Escape:
	case XKB_KEY_BackSpace:
		*button = KX_BTN_B;
		return true;
	case XKB_KEY_Page_Up:
		*button = KX_BTN_L1;
		return true;
	case XKB_KEY_Page_Down:
	case XKB_KEY_Tab:
		*button = KX_BTN_R1;
		return true;
	default:
		return false;
	}
}

static void handle_keyboard_key(struct wl_listener *listener, void *data) {
	struct kx_keyboard *keyboard =
		wl_container_of(listener, keyboard, key);
	struct kx_server *server = keyboard->server;
	struct wlr_keyboard_key_event *event = data;
	struct wlr_keyboard *wlr_keyboard = keyboard->wlr_keyboard;

	uint32_t keycode = event->keycode + 8;
	const xkb_keysym_t *syms = NULL;
	int count = xkb_state_key_get_syms(wlr_keyboard->xkb_state, keycode, &syms);

	/* 被桌面快捷键消费的按键，其释放事件也由合成器吞掉，
	 * 避免应用收到没有对应按下的释放事件。 */
	if (event->state == WL_KEYBOARD_KEY_STATE_RELEASED &&
			keyboard->consumed_keycode == event->keycode) {
		keyboard->consumed_keycode = 0;
		return;
	}

	/* 电源键由合成器统一处理，游戏模式与桌面模式都不得落入应用。
	 * 以 keysym 判断，兼容不同键盘布局与按键上报路径。 */
	bool power = false;
	for (int i = 0; i < count; i++) {
		if (syms[i] == XKB_KEY_XF86PowerOff) {
			power = true;
			break;
		}
	}
	if (power) {
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			if (server->game_mode ||
					server->config.power_key_action ==
						KX_POWER_KEY_SUSPEND) {
				kx_power_action(server, KX_POWER_SUSPEND);
			} else {
				kx_ui_power_toggle(server);
			}
		}
		return;
	}

	/* 游戏直通：合成器不截留任何按键，全部交给当前游戏窗口 */
	if (server->game_mode) {
		wlr_seat_set_keyboard(server->seat, wlr_keyboard);
		wlr_seat_keyboard_notify_key(server->seat, event->time_msec,
			event->keycode, event->state);
		return;
	}

	/* 音量键属于全局快捷键，输入法抓取键盘时也必须先消费。 */
	bool consumed = false;
	for (int i = 0; i < count; i++) {
		if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
			consumed |= handle_volume_key(server, syms[i]);
		}
	}
	if (consumed) {
		return;
	}

	/* 桌面快捷键先于输入法与界面分发；游戏模式已在上面整体让给应用。 */
	if (handle_desktop_shortcut(server, wlr_keyboard, event, syms, count)) {
		keyboard->consumed_keycode = event->keycode;
		return;
	}

	/* 启动器打开或首页无窗口时，物理键盘交给 LVGL；避免方向键与
	 * 回车落到不存在的应用。窗口存在时键盘继续送进应用。 */
	bool ui_capture = kx_ui_captures_keyboard(server);

	/* 输入法抓取键盘后，按键先交给输入法组合；输入法再用虚拟键盘
	 * 把最终字符送回 seat。界面接管键盘时跳过输入法，保证方向键与
	 * 确认键仍能操作启动器。 */
	if (!ui_capture && kx_text_input_handle_key(server, wlr_keyboard,
			event->time_msec, event->keycode, event->state)) {
		return;
	}

	if (ui_capture) {
		enum kx_btn button;
		bool pressed = event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
		for (int i = 0; i < count; i++) {
			if (ui_key_for_sym(syms[i], &button)) {
				kx_ui_handle_button(server, button, pressed);
				break;
			}
		}
		return;
	}

	wlr_seat_set_keyboard(server->seat, wlr_keyboard);
	wlr_seat_keyboard_notify_key(server->seat, event->time_msec, event->keycode,
		event->state);
}

static void handle_keyboard_modifiers(struct wl_listener *listener,
		void *data) {
	struct kx_keyboard *keyboard =
		wl_container_of(listener, keyboard, modifiers);
	struct kx_server *server = keyboard->server;
	bool ui_capture = kx_ui_captures_keyboard(server);
	if (!ui_capture && kx_text_input_handle_modifiers(server,
			keyboard->wlr_keyboard, &keyboard->wlr_keyboard->modifiers)) {
		return;
	}
	wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_modifiers(server->seat,
		&keyboard->wlr_keyboard->modifiers);
}

static void handle_keyboard_destroy(struct wl_listener *listener, void *data) {
	struct kx_keyboard *keyboard =
		wl_container_of(listener, keyboard, destroy);
	struct kx_server *server = keyboard->server;

	/* 必须先摘除 key/modifiers 监听，wlr_keyboard_finish 在释放路径上断言其为空 */
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	free(keyboard);

	/* 虚拟键盘退出后回落到仍存在的键盘，保持键盘能力可用 */
	if (!wl_list_empty(&server->keyboards)) {
		struct kx_keyboard *fallback = wl_container_of(
			server->keyboards.next, fallback, link);
		wlr_seat_set_keyboard(server->seat, fallback->wlr_keyboard);
	}
	kx_seat_update_capabilities(server);
}

static const char *keyboard_value(const char *configured, const char *name) {
	if (configured != NULL && *configured != '\0') {
		return configured;
	}
	const char *value = getenv(name);
	return value != NULL && *value != '\0' ? value : NULL;
}

static bool attach_keyboard(struct kx_server *server,
		struct wlr_keyboard *wlr_keyboard) {
	const struct kx_config *config = &server->config;
	struct xkb_rule_names rules = {
		.model = keyboard_value(config->keyboard_model, "XKB_DEFAULT_MODEL"),
		.layout = keyboard_value(config->keyboard_layout, "XKB_DEFAULT_LAYOUT"),
		.variant = keyboard_value(config->keyboard_variant,
			"XKB_DEFAULT_VARIANT"),
		.options = keyboard_value(config->keyboard_options,
			"XKB_DEFAULT_OPTIONS"),
	};

	/* 先分配状态再改键映射：后续步骤失败时键盘不加入 seat，也不留下半成品。 */
	struct kx_keyboard *keyboard = calloc(1, sizeof(*keyboard));
	if (keyboard == NULL) {
		wlr_log(WLR_ERROR, "无法为键盘分配状态");
		return false;
	}
	keyboard->server = server;
	keyboard->wlr_keyboard = wlr_keyboard;

	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (context == NULL) {
		wlr_log(WLR_ERROR, "无法创建键盘布局上下文");
		free(keyboard);
		return false;
	}
	struct xkb_keymap *keymap = xkb_keymap_new_from_names(context, &rules,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (keymap == NULL) {
		wlr_log(WLR_ERROR, "键盘布局 %s 无法编译，回退系统默认布局",
			rules.layout != NULL ? rules.layout : "默认");
		struct xkb_rule_names fallback = {0};
		keymap = xkb_keymap_new_from_names(context, &fallback,
			XKB_KEYMAP_COMPILE_NO_FLAGS);
	}
	if (keymap == NULL) {
		wlr_log(WLR_ERROR, "系统没有可用的键盘布局，跳过该键盘");
		xkb_context_unref(context);
		free(keyboard);
		return false;
	}
	wlr_keyboard_set_keymap(wlr_keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	wlr_keyboard_set_repeat_info(wlr_keyboard, 25, 400);
	kx_config_export_keyboard(config);

	keyboard->key.notify = handle_keyboard_key;
	wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
	keyboard->modifiers.notify = handle_keyboard_modifiers;
	wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
	keyboard->destroy.notify = handle_keyboard_destroy;
	wl_signal_add(&wlr_keyboard->base.events.destroy, &keyboard->destroy);

	wl_list_insert(&server->keyboards, &keyboard->link);
	wlr_seat_set_keyboard(server->seat, wlr_keyboard);
	if (server->active != NULL && server->active->surface != NULL) {
		wlr_seat_keyboard_notify_enter(server->seat,
			server->active->surface, wlr_keyboard->keycodes,
			wlr_keyboard->num_keycodes, &wlr_keyboard->modifiers);
	}
	kx_seat_update_capabilities(server);
	return true;
}

static void handle_new_input(struct wl_listener *listener, void *data) {
	struct kx_server *server = wl_container_of(listener, server, new_input);
	struct wlr_input_device *device = data;

	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		attach_keyboard(server, wlr_keyboard_from_input_device(device));
		break;
	case WLR_INPUT_DEVICE_POINTER:
		wlr_cursor_attach_input_device(server->cursor, device);
		if (server->input != NULL) {
			server->input->physical_pointer = true;
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr,
				"left_ptr");
		}
		break;
	case WLR_INPUT_DEVICE_SWITCH:
		kx_power_add_switch(server, device);
		break;
	default:
		break;
	}
}

static void handle_new_virtual_keyboard(struct wl_listener *listener,
		void *data) {
	struct kx_server *server =
		wl_container_of(listener, server, new_virtual_keyboard);
	struct wlr_virtual_keyboard_v1 *virtual_keyboard = data;
	attach_keyboard(server, &virtual_keyboard->keyboard);
}


void kx_seat_init(struct kx_server *server) {
	server->new_input.notify = handle_new_input;
	wl_signal_add(&server->backend->events.new_input, &server->new_input);

	server->request_set_cursor.notify = handle_request_set_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor,
		&server->request_set_cursor);

	server->request_set_selection.notify = handle_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection,
		&server->request_set_selection);

	server->cursor_motion.notify = handle_cursor_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = handle_cursor_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute,
		&server->cursor_motion_absolute);
	server->cursor_button.notify = handle_cursor_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = handle_cursor_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = handle_cursor_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	struct wlr_virtual_keyboard_manager_v1 *virtual_keyboard =
		wlr_virtual_keyboard_manager_v1_create(server->display);
	server->new_virtual_keyboard.notify = handle_new_virtual_keyboard;
	wl_signal_add(&virtual_keyboard->events.new_virtual_keyboard,
		&server->new_virtual_keyboard);
}
