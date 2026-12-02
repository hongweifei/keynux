/* 中文输入：text-input-v3 与 input-method-v2 的合成器侧桥接。 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

struct kx_server;
struct kx_text_input;
struct wlr_keyboard;
struct wlr_keyboard_modifiers;
struct wlr_surface;

struct kx_ime_state {
	bool manager;
	bool method;
	bool active;
	int text_inputs;
	int popups;
};

struct kx_text_input *kx_text_input_create(struct kx_server *server);
void kx_text_input_destroy(struct kx_text_input *text_input);

/* 窗口几何变化后重算候选窗位置。 */
void kx_text_input_refresh(struct kx_server *server);

/* 键盘焦点变化时同步输入法上下文；surface 为 NULL 表示失焦。 */
void kx_text_input_set_focus(struct kx_server *server,
	struct wlr_surface *surface);

/* 输入法抓取键盘期间转发按键与修饰键，返回 true 表示事件已被消费。 */
bool kx_text_input_handle_key(struct kx_server *server,
	struct wlr_keyboard *keyboard, uint32_t time, uint32_t keycode,
	uint32_t state);
bool kx_text_input_handle_modifiers(struct kx_server *server,
	struct wlr_keyboard *keyboard,
	struct wlr_keyboard_modifiers *modifiers);

void kx_text_input_get_state(struct kx_server *server,
	struct kx_ime_state *state);
