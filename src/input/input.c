/* keynux-input：把手柄按键与摇杆转换为桌面输入。
 *
 * 手柄走独立 evdev 通道（而非 libinput 转发），原因是和弦热键需要在按住
 * 修饰键时独占设备（EVIOCGRAB），避免同一次按键既触发窗口操作又进入应用。
 * 普通状态下不抓取设备，模拟器与游戏仍能直接读取 /dev/input。
 */
#include "keynux/core.h"
#include "keynux/app.h"
#include "keynux/focus.h"
#include "keynux/layout.h"

#include "keynux/game.h"
#include "keynux/input.h"
#include "keynux/view.h"
#include "keynux/ui.h"

#include "pad.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <limits.h>
#include <unistd.h>

#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#define KX_TICK_MS 8
#define KX_DPAD_POINTER_SPEED 260.0

static uint64_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void notify_pointer_button(struct kx_input *input, uint32_t button,
		bool pressed) {
	struct kx_server *server = input->server;
	/* 按键前先按当前位置重新命中，保证刚移动或键盘刚映射时也有焦点 */
	kx_server_pointer_motion(server);
	if (server->seat->pointer_state.focused_surface == NULL) {
		return;
	}
	wlr_seat_pointer_notify_button(server->seat, (uint32_t)now_ms(), button,
		(enum wl_pointer_button_state)(pressed
			? WL_POINTER_BUTTON_STATE_PRESSED
			: WL_POINTER_BUTTON_STATE_RELEASED));
	wlr_seat_pointer_notify_frame(server->seat);
}

static void nudge_pointer(struct kx_input *input, double dx, double dy) {
	struct kx_server *server = input->server;
	wlr_cursor_move(server->cursor, NULL, dx, dy);
	kx_server_pointer_motion(server);
}

static void handle_chord(struct kx_input *input, enum kx_btn btn) {
	struct kx_server *server = input->server;

	if (input->buttons_down & (1u << KX_BTN_SELECT)) {
		/* Select 组合：键盘与精细指针 */
		switch (btn) {
		case KX_BTN_START:
			kx_input_toggle_osk(input);
			break;
		case KX_BTN_LEFT:
			nudge_pointer(input, -16, 0);
			break;
		case KX_BTN_RIGHT:
			nudge_pointer(input, 16, 0);
			break;
		case KX_BTN_UP:
			nudge_pointer(input, 0, -16);
			break;
		case KX_BTN_DOWN:
			nudge_pointer(input, 0, 16);
			break;
		case KX_BTN_A:
			notify_pointer_button(input, BTN_LEFT, true);
			notify_pointer_button(input, BTN_LEFT, false);
			break;
		default:
			break;
		}
		return;
	}

	/* L1 组合：窗口管理 */
	if (!(input->buttons_down & (1u << KX_BTN_L1))) {
		return;
	}
	switch (btn) {
	case KX_BTN_LEFT:
	case KX_BTN_UP:
		kx_layout_focus_next(server, -1);
		kx_ui_toast(server, "切换到上一标签");
		break;
	case KX_BTN_RIGHT:
	case KX_BTN_DOWN:
		kx_layout_focus_next(server, 1);
		kx_ui_toast(server, "切换到下一标签");
		break;
	case KX_BTN_A:
		kx_layout_close_active(server);
		kx_ui_toast(server, "关闭窗口");
		break;
	case KX_BTN_Y:
		kx_ui_launcher_toggle(server);
		break;
	case KX_BTN_X:
		if (server->active != NULL) {
			kx_view_toggle_zoom(server->active);
			kx_ui_toast(server, "缩放模式已切换");
		}
		break;
	case KX_BTN_B:
		kx_layout_set_mode(server, server->layout_mode == KX_LAYOUT_KIOSK
			? KX_LAYOUT_TABBED : KX_LAYOUT_KIOSK);
		kx_ui_toast(server, server->layout_mode == KX_LAYOUT_KIOSK
			? "独占布局" : "标签布局");
		break;
	case KX_BTN_START:
		kx_input_toggle_osk(input);
		break;
	case KX_BTN_MENU:
		kx_server_terminate(server);
		break;
	case KX_BTN_R1:
		if (server->active != NULL) {
			kx_game_enter(server, server->active);
		}
		break;
	default:
		break;
	}
}

void kx_input_handle_button(struct kx_input *input, enum kx_btn btn,
		bool pressed) {
	struct kx_server *server = input->server;
	uint32_t bit = 1u << btn;

	/* 游戏直通：组合键全部让给应用，只保留 L1+R1+Menu 退出 */
	if (input->game_mode) {
		if (pressed) {
			if (input->buttons_down & bit) {
				return;
			}
			input->buttons_down |= bit;
			if ((input->buttons_down & (1u << KX_BTN_L1)) &&
					(input->buttons_down & (1u << KX_BTN_R1)) &&
					(input->buttons_down & (1u << KX_BTN_MENU))) {
				kx_game_exit(server);
			}
		} else {
			input->buttons_down &= ~bit;
		}
		return;
	}

	if (kx_ui_launcher_is_open(server)) {
		kx_ui_handle_button(server, btn, pressed);
		return;
	}

	if (kx_ui_handle_button(server, btn, pressed)) {
		return;
	}

	/* 键盘打开时 B 直接收起，避免用户只能记住组合键 */
	if (pressed && btn == KX_BTN_B && server->osk_visible) {
		kx_input_hide_osk(input);
		kx_ui_toast(server, "屏幕键盘已关闭");
		return;
	}

	if (pressed) {
		input->buttons_down |= bit;
	} else {
		input->buttons_down &= ~bit;
	}

	bool modifier = btn == KX_BTN_L1 || btn == KX_BTN_SELECT;

	if (modifier && pressed) {
		input->mod_held = true;
		input->chord_consumed = false;
		kx_pad_set_grab(input, true);
		return;
	}
	if (modifier && !pressed) {
		bool other = btn == KX_BTN_L1
			? (input->buttons_down & (1u << KX_BTN_SELECT))
			: (input->buttons_down & (1u << KX_BTN_L1));
		if (!other) {
			input->mod_held = false;
			kx_pad_set_grab(input, false);
			if (btn == KX_BTN_SELECT && !input->chord_consumed) {
				/* 单选 Select 打开短时指针模式，供无摇杆机型点击对话框 */
				input->tap_until_ms = now_ms() +
					(uint64_t)server->config.pointer_tap_hold_ms;
				kx_ui_toast(server, "指针模式：十字键移动指针，R1 执行点击");
			}
		}
		return;
	}

	if (input->mod_held) {
		if (pressed) {
			input->chord_consumed = true;
			handle_chord(input, btn);
		}
		return;
	}

	/* 单独按下 R3 锁定指针模式 */
	if (btn == KX_BTN_R3 && pressed) {
		input->locked = !input->locked;
		kx_ui_toast(server, input->locked ? "指针模式已开启" : "指针模式已关闭");
		return;
	}

	if (kx_input_pointer_mode(input)) {
		/* 指针模式下每次按键都续期，避免按住方向键移动时模式提前结束 */
		if (pressed) {
			input->tap_until_ms = now_ms() +
				(uint64_t)server->config.pointer_tap_hold_ms;
		}
		switch (btn) {
		case KX_BTN_LEFT:
			if (pressed) nudge_pointer(input, -16, 0);
			return;
		case KX_BTN_RIGHT:
			if (pressed) nudge_pointer(input, 16, 0);
			return;
		case KX_BTN_UP:
			if (pressed) nudge_pointer(input, 0, -16);
			return;
		case KX_BTN_DOWN:
			if (pressed) nudge_pointer(input, 0, 16);
			return;
		case KX_BTN_A:
			if (pressed) {
				notify_pointer_button(input, BTN_LEFT, true);
				notify_pointer_button(input, BTN_LEFT, false);
			}
			return;
		case KX_BTN_B:
			if (pressed) {
				notify_pointer_button(input, BTN_RIGHT, true);
				notify_pointer_button(input, BTN_RIGHT, false);
			}
			return;
		case KX_BTN_R1:
			notify_pointer_button(input, BTN_LEFT, pressed);
			return;
		case KX_BTN_R2:
			notify_pointer_button(input, BTN_RIGHT, pressed);
			return;
		default:
			break;
		}
	}
}

void kx_input_update_stick(struct kx_input *input, int axis, int value,
		int minimum, int maximum) {
	struct kx_config *config = &input->server->config;
	/* 设备树可能给出反向区间（如 4096..0），按 min/max 归一化可自动纠正方向 */
	double center = (minimum + maximum) / 2.0;
	double half_range = (maximum - minimum) / 2.0;
	double normalized = half_range != 0.0
		? (value - center) / half_range : 0.0;
	if (normalized > 1.0) normalized = 1.0;
	if (normalized < -1.0) normalized = -1.0;

	if (axis == 0) {
		input->stick_x = normalized;
	} else if (axis == 1) {
		input->stick_y = normalized;
	}

	double magnitude = sqrt(input->stick_x * input->stick_x +
		input->stick_y * input->stick_y);
	if (magnitude < config->pointer_deadzone) {
		input->velocity_x = 0;
		input->velocity_y = 0;
		return;
	}
	double scaled = (magnitude - config->pointer_deadzone) /
		(1.0 - config->pointer_deadzone);
	scaled = pow(scaled, config->pointer_curve);
	input->velocity_x = input->stick_x / magnitude * scaled *
		config->pointer_max_speed;
	input->velocity_y = input->stick_y / magnitude * scaled *
		config->pointer_max_speed;
}

static void update_cursor_visibility(struct kx_input *input) {
	struct kx_server *server = input->server;
	bool visible = kx_input_pointer_mode(input) ||
		(input->physical_pointer && !input->cursor_hidden &&
			!input->game_mode);
	if (visible) {
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "left_ptr");
	} else {
		wlr_cursor_set_surface(server->cursor, NULL, 0, 0);
		/* 没有实体鼠标时清掉悬停焦点，避免退出指针模式后残留高亮。 */
		if (!input->physical_pointer) {
			wlr_seat_pointer_clear_focus(server->seat);
		}
	}
}

void kx_input_mouse_activity(struct kx_input *input) {
	if (input == NULL) {
		return;
	}
	if (!input->physical_pointer) {
		input->physical_pointer = true;
		if (!input->game_mode && !input->cursor_hidden) {
			update_cursor_visibility(input);
		}
	}
}

void kx_input_pointer_region(struct kx_input *input, bool over_client) {
	if (input == NULL || over_client || input->game_mode) {
		return;
	}
	/* 离开客户端表面后恢复合成器光标；客户端隐藏的光标不再延续。 */
	input->cursor_hidden = false;
	if (input->physical_pointer || kx_input_pointer_mode(input)) {
		wlr_cursor_set_xcursor(input->server->cursor,
			input->server->cursor_mgr, "left_ptr");
	}
}

static int handle_tick(void *data) {
	struct kx_input *input = data;
	struct kx_server *server = input->server;

	bool should_be_active = input->locked || input->client_wants ||
		now_ms() < input->tap_until_ms;
	if (should_be_active != input->pointer_mode) {
		input->pointer_mode = should_be_active;
		update_cursor_visibility(input);
	}

	if (input->pointer_mode) {
		double step = KX_TICK_MS / 1000.0;
		double dx = 0, dy = 0;
		if (input->buttons_down & (1u << KX_BTN_LEFT)) dx -= 1;
		if (input->buttons_down & (1u << KX_BTN_RIGHT)) dx += 1;
		if (input->buttons_down & (1u << KX_BTN_UP)) dy -= 1;
		if (input->buttons_down & (1u << KX_BTN_DOWN)) dy += 1;
		if (dx != 0 || dy != 0) {
			wlr_cursor_move(server->cursor, NULL,
				dx * KX_DPAD_POINTER_SPEED * step,
				dy * KX_DPAD_POINTER_SPEED * step);
			kx_server_pointer_motion(server);
		}
		if (input->velocity_x != 0 || input->velocity_y != 0) {
			wlr_cursor_move(server->cursor, NULL,
				input->velocity_x * step, input->velocity_y * step);
			kx_server_pointer_motion(server);
		}
	}

	/* 回收已退出的屏幕键盘进程，避免僵尸 */
	if (input->osk_pid > 0) {
		int status = 0;
		if (waitpid(input->osk_pid, &status, WNOHANG) == input->osk_pid) {
			input->osk_pid = -1;
			server->osk_visible = false;
		}
	}

	wl_event_source_timer_update(input->tick, KX_TICK_MS);
	return 0;
}

bool kx_input_pointer_mode(struct kx_input *input) {
	if (input == NULL) {
		return false;
	}
	return input->locked || input->client_wants ||
		now_ms() < input->tap_until_ms;
}

void kx_input_set_pointer_mode(struct kx_input *input, bool enabled) {
	if (input == NULL) {
		return;
	}
	if (input->client_wants == enabled) {
		return;
	}
	input->client_wants = enabled;
	update_cursor_visibility(input);
}

void kx_input_set_game_mode(struct kx_input *input, bool enabled) {
	if (input == NULL || input->game_mode == enabled) {
		return;
	}
	input->game_mode = enabled;
	input->buttons_down = 0;
	input->mod_held = false;
	input->chord_consumed = false;
	input->locked = false;
	input->client_wants = false;
	input->cursor_hidden = enabled;
	input->tap_until_ms = 0;
	if (enabled && input->osk_pid > 0) {
		kx_input_hide_osk(input);
	}
	kx_pad_set_grab(input, false);
	update_cursor_visibility(input);
}

void kx_input_hide_osk(struct kx_input *input) {
	if (input == NULL || input->osk_pid <= 0) {
		return;
	}
	kill(input->osk_pid, SIGKILL);
	input->osk_pid = -1;
	input->server->osk_visible = false;
}

void kx_input_toggle_osk(struct kx_input *input) {
	struct kx_server *server = input->server;
	if (input->osk_pid > 0) {
		kx_input_hide_osk(input);
		kx_ui_toast(server, "屏幕键盘已关闭");
		return;
	}

	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		execl("/bin/sh", "sh", "-c", server->config.osk_command, (char *)NULL);
		_exit(127);
	}
	if (pid < 0) {
		wlr_log_errno(WLR_ERROR, "无法启动屏幕键盘");
		return;
	}
	input->osk_pid = pid;
	server->osk_visible = true;
	kx_ui_toast(server, "屏幕键盘已打开，按 B 关闭");
}

struct kx_input *kx_input_create(struct kx_server *server) {
	struct kx_input *input = calloc(1, sizeof(*input));
	input->server = server;
	input->osk_pid = -1;
	wl_list_init(&input->devices);

	input->loop = wl_display_get_event_loop(server->display);
	input->inotify_fd = -1;
	input->tick = wl_event_loop_add_timer(input->loop, handle_tick, input);
	wl_event_source_timer_update(input->tick, KX_TICK_MS);

	kx_pad_init(input);
	return input;
}

void kx_input_destroy(struct kx_input *input) {
	if (input == NULL) {
		return;
	}
	kx_input_hide_osk(input);
	kx_pad_destroy(input);
	free(input);
}
