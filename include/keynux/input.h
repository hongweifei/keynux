/* 交互引擎：手柄 evdev 监听、虚拟指针、和弦热键、屏幕键盘 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <wayland-server-core.h>

struct kx_server;

enum kx_btn {
	KX_BTN_A = 0,   /* BTN_EAST  */
	KX_BTN_B,       /* BTN_SOUTH */
	KX_BTN_X,       /* BTN_NORTH */
	KX_BTN_Y,       /* BTN_WEST  */
	KX_BTN_UP,      /* BTN_DPAD_UP */
	KX_BTN_DOWN,
	KX_BTN_LEFT,
	KX_BTN_RIGHT,
	KX_BTN_L1,      /* BTN_TL   */
	KX_BTN_L2,      /* BTN_TL2  */
	KX_BTN_R1,      /* BTN_TR   */
	KX_BTN_R2,      /* BTN_TR2  */
	KX_BTN_SELECT,
	KX_BTN_START,
	KX_BTN_MENU,    /* BTN_MODE */
	KX_BTN_L3,      /* BTN_THUMBL */
	KX_BTN_R3,      /* BTN_THUMBR */
	KX_BTN_COUNT,
};

struct kx_input {
	struct kx_server *server;
	struct wl_event_loop *loop;
	struct wl_event_source *tick;
	struct wl_event_source *rescan;
	struct wl_event_source *input_watch;
	int inotify_fd;
	struct wl_list devices;

	double stick_x, stick_y;
	double velocity_x, velocity_y;

	bool pointer_mode;      /* 当前是否将指针事件投递给应用 */
	bool client_wants;      /* 客户端设置过光标 */
	bool locked;            /* R3 显式锁定 */
	bool game_mode;         /* 游戏直通：不抓取、不处理界面组合键 */
	bool physical_pointer;  /* 已接入实体鼠标：光标不依赖手柄指针模式 */
	bool cursor_hidden;     /* 当前客户端要求隐藏光标 */
	uint64_t tap_until_ms;  /* 单选 Select 后的短时指针窗口 */
	uint32_t last_scroll_ms; /* 合成器界面的滚轮节流时间戳 */

	uint32_t buttons_down;
	bool mod_held;
	bool chord_consumed;

	int osk_pid;
};

struct kx_input *kx_input_create(struct kx_server *server);
void kx_input_destroy(struct kx_input *input);

/* 屏幕键盘 */
void kx_input_toggle_osk(struct kx_input *input);
void kx_input_hide_osk(struct kx_input *input);

/* 指针模式查询与设置 */
bool kx_input_pointer_mode(struct kx_input *input);
void kx_input_set_pointer_mode(struct kx_input *input, bool enabled);

/* 实体鼠标：标记指针活动，并按命中区域恢复合成器光标 */
void kx_input_mouse_activity(struct kx_input *input);
void kx_input_pointer_region(struct kx_input *input, bool over_client);

/* 游戏直通：关闭组合键抓取，把全部手柄输入留给应用 */
void kx_input_set_game_mode(struct kx_input *input, bool enabled);
