/* 中文输入：把 text-input-v3 的客户端状态转给 input-method-v2，
 * 并把输入法的预编辑、提交与候选窗送回客户端。
 *
 * 输入法（fcitx5）通过 zwp_input_method_v2 接入；抓取键盘期间按键由
 * 本模块转发，输入法再用虚拟键盘把最终字符送回合成器。 */
#include "keynux/core.h"
#include "keynux/output.h"
#include "keynux/text_input.h"
#include "keynux/view.h"

#include <stdlib.h>
#include <string.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/util/box.h>
#include <wlr/util/log.h>

struct kx_text_input {
	struct wl_list link;
	struct kx_text_input_relay *relay;
	struct wlr_text_input_v3 *input;
	struct wlr_surface *pending_focus;

	struct wl_listener enable;
	struct wl_listener commit;
	struct wl_listener disable;
	struct wl_listener destroy;
	struct wl_listener pending_destroy;
};

struct kx_text_popup {
	struct wl_list link;
	struct kx_text_input_relay *relay;
	struct wlr_input_popup_surface_v2 *popup;
	struct wlr_scene_tree *tree;

	struct wl_listener destroy;
	struct wl_listener commit;
	struct wl_listener map;
	struct wl_listener unmap;
};

struct kx_text_input_relay {
	struct kx_server *server;
	struct wlr_text_input_manager_v3 *text_input_manager;
	struct wlr_input_method_manager_v2 *input_method_manager;
	struct wlr_input_method_v2 *input_method;
	struct wl_list text_inputs;
	struct wl_list popups;

	struct wl_listener new_text_input;
	struct wl_listener new_input_method;
	struct wl_listener im_commit;
	struct wl_listener im_grab_keyboard;
	struct wl_listener im_destroy;
	struct wl_listener im_new_popup;
	struct wl_listener grab_destroy;
	struct wlr_keyboard *grab_keyboard;
	bool grab_listening;
};

static struct kx_text_input *focused_text_input(
		struct kx_text_input_relay *relay) {
	struct kx_text_input *text_input;
	wl_list_for_each(text_input, &relay->text_inputs, link) {
		if (text_input->input->focused_surface != NULL) {
			return text_input;
		}
	}
	return NULL;
}

static struct kx_view *view_for_surface(struct kx_server *server,
		struct wlr_surface *surface) {
	if (surface == NULL) {
		return NULL;
	}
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

static bool popup_cursor_rect(struct kx_text_input *text_input,
		struct wlr_box *rect) {
	if ((text_input->input->active_features &
			WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE) == 0) {
		return false;
	}
	*rect = text_input->input->current.cursor_rectangle;
	return rect->width > 0 && rect->height > 0;
}

static void popup_update(struct kx_text_popup *popup) {
	struct kx_text_input_relay *relay = popup->relay;
	struct kx_text_input *text_input = focused_text_input(relay);
	if (popup->tree == NULL || text_input == NULL ||
			text_input->input->focused_surface == NULL) {
		if (popup->tree != NULL) {
			wlr_scene_node_set_enabled(&popup->tree->node, false);
		}
		return;
	}

	struct kx_view *view = view_for_surface(relay->server,
		text_input->input->focused_surface);
	if (view == NULL || view->output == NULL || !view->mapped ||
			view->surface == NULL) {
		wlr_scene_node_set_enabled(&popup->tree->node, false);
		return;
	}

	int surface_width = view->surface->current.width;
	int surface_height = view->surface->current.height;
	if (surface_width <= 0 || surface_height <= 0) {
		wlr_scene_node_set_enabled(&popup->tree->node, false);
		return;
	}

	double scale_x = (double)view->geom.width / surface_width;
	double scale_y = (double)view->geom.height / surface_height;
	struct wlr_box rect;
	bool has_rect = popup_cursor_rect(text_input, &rect);
	double cursor_x = view->geom.x;
	double cursor_y = view->geom.y + view->geom.height;
	double cursor_w = 0;
	double cursor_h = 0;
	if (has_rect) {
		cursor_x += rect.x * scale_x;
		cursor_y = view->geom.y + rect.y * scale_y;
		cursor_w = rect.width * scale_x;
		cursor_h = rect.height * scale_y;
	}

	int popup_width = popup->popup->surface->current.width;
	int popup_height = popup->popup->surface->current.height;
	if (popup_width <= 0 || popup_height <= 0) {
		wlr_scene_node_set_enabled(&popup->tree->node, false);
		return;
	}

	struct kx_output *output = view->output;
	int left = output->x;
	int top = output->y + KX_BAR_HEIGHT;
	int right = output->x + output->width;
	int bottom = output->y + output->height;
	int x = (int)cursor_x;
	int y = (int)(cursor_y + cursor_h);

	if (x + popup_width > right && cursor_x + cursor_w > left) {
		x = (int)(cursor_x + cursor_w) - popup_width;
	}
	if (x < left) x = left;
	if (x + popup_width > right) x = right - popup_width;
	if (y + popup_height > bottom) y = (int)cursor_y - popup_height;
	if (y < top) y = top;
	if (y + popup_height > bottom) y = bottom - popup_height;

	wlr_scene_node_set_position(&popup->tree->node, x, y);
	wlr_scene_node_set_enabled(&popup->tree->node, true);

	if (has_rect) {
		struct wlr_box box = {
			.x = (int)(cursor_x - x),
			.y = (int)(cursor_y - y),
			.width = (int)(cursor_w > 0 ? cursor_w : 1),
			.height = (int)(cursor_h > 0 ? cursor_h : 1),
		};
		wlr_input_popup_surface_v2_send_text_input_rectangle(popup->popup,
			&box);
	}
}

static void relay_update_popups(struct kx_text_input_relay *relay) {
	struct kx_text_popup *popup;
	wl_list_for_each(popup, &relay->popups, link) {
		popup_update(popup);
	}
}

static void relay_send_im_state(struct kx_text_input_relay *relay,
		struct wlr_text_input_v3 *input) {
	if (relay->input_method == NULL) {
		return;
	}
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) {
		wlr_input_method_v2_send_surrounding_text(relay->input_method,
			input->current.surrounding.text,
			input->current.surrounding.cursor,
			input->current.surrounding.anchor);
	}
	wlr_input_method_v2_send_text_change_cause(relay->input_method,
		input->current.text_change_cause);
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE) {
		wlr_input_method_v2_send_content_type(relay->input_method,
			input->current.content_type.hint,
			input->current.content_type.purpose);
	}
	wlr_input_method_v2_send_done(relay->input_method);
	relay_update_popups(relay);
}

static void relay_disable_text_input(struct kx_text_input_relay *relay,
		struct wlr_text_input_v3 *input) {
	if (relay->input_method == NULL) {
		return;
	}
	wlr_input_method_v2_send_deactivate(relay->input_method);
	relay_send_im_state(relay, input);
}

static void text_input_set_pending(struct kx_text_input *text_input,
		struct wlr_surface *surface) {
	if (text_input->pending_focus == surface) {
		return;
	}
	if (text_input->pending_focus != NULL) {
		wl_list_remove(&text_input->pending_destroy.link);
		wl_list_init(&text_input->pending_destroy.link);
	}
	text_input->pending_focus = surface;
	if (surface != NULL) {
		wl_signal_add(&surface->events.destroy,
			&text_input->pending_destroy);
	}
}

static void handle_pending_destroy(struct wl_listener *listener, void *data) {
	struct kx_text_input *text_input =
		wl_container_of(listener, text_input, pending_destroy);
	(void)data;
	text_input->pending_focus = NULL;
	wl_list_remove(&text_input->pending_destroy.link);
	wl_list_init(&text_input->pending_destroy.link);
}

static void handle_text_input_enable(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_input *text_input =
		wl_container_of(listener, text_input, enable);
	struct kx_text_input_relay *relay = text_input->relay;
	if (text_input->input->focused_surface == NULL ||
			relay->input_method == NULL ||
			focused_text_input(relay) != text_input) {
		return;
	}
	wlr_input_method_v2_send_activate(relay->input_method);
	relay_send_im_state(relay, text_input->input);
}

static void handle_text_input_commit(struct wl_listener *listener,
		void *data) {
	(void)data;
	struct kx_text_input *text_input =
		wl_container_of(listener, text_input, commit);
	struct kx_text_input_relay *relay = text_input->relay;
	if (text_input->input->focused_surface == NULL ||
			!text_input->input->current_enabled ||
			focused_text_input(relay) != text_input) {
		return;
	}
	if (relay->input_method != NULL && !relay->input_method->active) {
		wlr_input_method_v2_send_activate(relay->input_method);
	}
	relay_send_im_state(relay, text_input->input);
}

static void handle_text_input_disable(struct wl_listener *listener,
		void *data) {
	(void)data;
	struct kx_text_input *text_input =
		wl_container_of(listener, text_input, disable);
	if (text_input->input->focused_surface == NULL ||
			focused_text_input(text_input->relay) != text_input) {
		return;
	}
	relay_disable_text_input(text_input->relay, text_input->input);
}

static void handle_text_input_destroy(struct wl_listener *listener,
		void *data) {
	(void)data;
	struct kx_text_input *text_input =
		wl_container_of(listener, text_input, destroy);
	if (text_input->input->current_enabled) {
		relay_disable_text_input(text_input->relay, text_input->input);
	}
	text_input_set_pending(text_input, NULL);
	wl_list_remove(&text_input->enable.link);
	wl_list_remove(&text_input->commit.link);
	wl_list_remove(&text_input->disable.link);
	wl_list_remove(&text_input->destroy.link);
	wl_list_remove(&text_input->link);
	struct kx_text_input_relay *relay = text_input->relay;
	free(text_input);
	relay_update_popups(relay);
}

static void handle_new_text_input(struct wl_listener *listener, void *data) {
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, new_text_input);
	struct wlr_text_input_v3 *input = data;
	if (input->seat != relay->server->seat) {
		return;
	}
	struct kx_text_input *text_input = calloc(1, sizeof(*text_input));
	if (text_input == NULL) {
		return;
	}
	text_input->relay = relay;
	text_input->input = input;
	wl_list_init(&text_input->pending_destroy.link);

	text_input->enable.notify = handle_text_input_enable;
	wl_signal_add(&input->events.enable, &text_input->enable);
	text_input->commit.notify = handle_text_input_commit;
	wl_signal_add(&input->events.commit, &text_input->commit);
	text_input->disable.notify = handle_text_input_disable;
	wl_signal_add(&input->events.disable, &text_input->disable);
	text_input->destroy.notify = handle_text_input_destroy;
	wl_signal_add(&input->events.destroy, &text_input->destroy);
	text_input->pending_destroy.notify = handle_pending_destroy;

	wl_list_insert(&relay->text_inputs, &text_input->link);
}

static void handle_im_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, im_commit);
	struct kx_text_input *text_input = focused_text_input(relay);
	if (text_input == NULL || relay->input_method == NULL) {
		return;
	}
	struct wlr_input_method_v2 *method = relay->input_method;
	if (method->current.preedit.text != NULL) {
		wlr_text_input_v3_send_preedit_string(text_input->input,
			method->current.preedit.text,
			method->current.preedit.cursor_begin,
			method->current.preedit.cursor_end);
	}
	if (method->current.commit_text != NULL) {
		wlr_text_input_v3_send_commit_string(text_input->input,
			method->current.commit_text);
	}
	if (method->current.delete.before_length > 0 ||
			method->current.delete.after_length > 0) {
		wlr_text_input_v3_send_delete_surrounding_text(text_input->input,
			method->current.delete.before_length,
			method->current.delete.after_length);
	}
	wlr_text_input_v3_send_done(text_input->input);
}

static void handle_grab_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, grab_destroy);
	wl_list_remove(&relay->grab_destroy.link);
	wl_list_init(&relay->grab_destroy.link);

	relay->grab_listening = false;
	struct wlr_keyboard *keyboard = relay->grab_keyboard;
	relay->grab_keyboard = NULL;
	if (keyboard == NULL) {
		return;
	}
	wlr_seat_set_keyboard(relay->server->seat, keyboard);
	wlr_seat_keyboard_notify_modifiers(relay->server->seat,
		&keyboard->modifiers);
}

static void handle_im_grab_keyboard(struct wl_listener *listener, void *data) {
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, im_grab_keyboard);
	struct wlr_input_method_keyboard_grab_v2 *grab = data;
	struct wlr_keyboard *keyboard =
		wlr_seat_get_keyboard(relay->server->seat);
	if (keyboard != NULL) {
		wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	}
	relay->grab_keyboard = keyboard;
	if (!relay->grab_listening) {
		relay->grab_listening = true;
		relay->grab_destroy.notify = handle_grab_destroy;
		wl_signal_add(&grab->events.destroy, &relay->grab_destroy);
	}
}

static void handle_im_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, im_destroy);
	wl_list_remove(&relay->im_commit.link);
	wl_list_remove(&relay->im_grab_keyboard.link);
	wl_list_remove(&relay->im_destroy.link);
	wl_list_remove(&relay->im_new_popup.link);
	if (relay->grab_listening) {
		wl_list_remove(&relay->grab_destroy.link);
		wl_list_init(&relay->grab_destroy.link);
		relay->grab_listening = false;
		relay->grab_keyboard = NULL;
	}
	relay->input_method = NULL;

	struct kx_text_input *text_input = focused_text_input(relay);
	if (text_input != NULL) {
		text_input_set_pending(text_input,
			text_input->input->focused_surface);
		wlr_text_input_v3_send_leave(text_input->input);
	}
	relay_update_popups(relay);
}

static void handle_popup_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_popup *popup =
		wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->destroy.link);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->map.link);
	wl_list_remove(&popup->unmap.link);
	wl_list_remove(&popup->link);
	if (popup->tree != NULL) {
		wlr_scene_node_destroy(&popup->tree->node);
	}
	free(popup);
}

static void handle_popup_commit(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_popup *popup =
		wl_container_of(listener, popup, commit);
	popup_update(popup);
}

static void handle_popup_map(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_popup *popup =
		wl_container_of(listener, popup, map);
	popup_update(popup);
}

static void handle_popup_unmap(struct wl_listener *listener, void *data) {
	(void)data;
	struct kx_text_popup *popup =
		wl_container_of(listener, popup, unmap);
	if (popup->tree != NULL) {
		wlr_scene_node_set_enabled(&popup->tree->node, false);
	}
}

static void handle_im_new_popup(struct wl_listener *listener, void *data) {
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, im_new_popup);
	struct wlr_input_popup_surface_v2 *surface = data;
	struct kx_text_popup *popup = calloc(1, sizeof(*popup));
	if (popup == NULL) {
		return;
	}
	popup->relay = relay;
	popup->popup = surface;
	popup->tree = wlr_scene_subsurface_tree_create(relay->server->ime_tree,
		surface->surface);
	if (popup->tree == NULL) {
		free(popup);
		return;
	}
	wlr_scene_node_set_enabled(&popup->tree->node, false);

	popup->destroy.notify = handle_popup_destroy;
	wl_signal_add(&surface->events.destroy, &popup->destroy);
	popup->commit.notify = handle_popup_commit;
	wl_signal_add(&surface->surface->events.commit, &popup->commit);
	popup->map.notify = handle_popup_map;
	wl_signal_add(&surface->surface->events.map, &popup->map);
	popup->unmap.notify = handle_popup_unmap;
	wl_signal_add(&surface->surface->events.unmap, &popup->unmap);
	wl_list_insert(&relay->popups, &popup->link);
	popup_update(popup);
}

static void handle_new_input_method(struct wl_listener *listener, void *data) {
	struct kx_text_input_relay *relay =
		wl_container_of(listener, relay, new_input_method);
	struct wlr_input_method_v2 *method = data;
	if (method->seat != relay->server->seat) {
		return;
	}
	if (relay->input_method != NULL) {
		wlr_input_method_v2_send_unavailable(method);
		return;
	}
	relay->input_method = method;
	relay->im_commit.notify = handle_im_commit;
	wl_signal_add(&method->events.commit, &relay->im_commit);
	relay->im_grab_keyboard.notify = handle_im_grab_keyboard;
	wl_signal_add(&method->events.grab_keyboard, &relay->im_grab_keyboard);
	relay->im_destroy.notify = handle_im_destroy;
	wl_signal_add(&method->events.destroy, &relay->im_destroy);
	relay->im_new_popup.notify = handle_im_new_popup;
	wl_signal_add(&method->events.new_popup_surface,
		&relay->im_new_popup);

	struct kx_text_input *pending = NULL;
	struct kx_text_input *text_input;
	wl_list_for_each(text_input, &relay->text_inputs, link) {
		if (text_input->pending_focus == NULL) {
			continue;
		}
		if (pending == NULL) {
			pending = text_input;
		}
		/* 多个客户端同时等待输入法时，优先恢复活动窗口的那一个。 */
		if (relay->server->active != NULL &&
				view_for_surface(relay->server,
					text_input->pending_focus) == relay->server->active) {
			pending = text_input;
			break;
		}
	}
	if (pending != NULL) {
		struct wlr_surface *surface = pending->pending_focus;
		text_input_set_pending(pending, NULL);
		wlr_text_input_v3_send_enter(pending->input, surface);
		if (pending->input->current_enabled) {
			wlr_input_method_v2_send_activate(relay->input_method);
			relay_send_im_state(relay, pending->input);
		}
	}
	relay_update_popups(relay);
	wlr_log(WLR_INFO, "输入法已接入");
}

void kx_text_input_set_focus(struct kx_server *server,
		struct wlr_surface *surface) {
	if (server == NULL || server->text_input == NULL) {
		return;
	}
	struct kx_text_input_relay *relay =
		(struct kx_text_input_relay *)server->text_input;
	struct kx_text_input *text_input;
	wl_list_for_each(text_input, &relay->text_inputs, link) {
		if (text_input->pending_focus != NULL) {
			if (surface != text_input->pending_focus) {
				text_input_set_pending(text_input, NULL);
			}
		} else if (text_input->input->focused_surface != NULL) {
			if (surface != text_input->input->focused_surface) {
				wlr_text_input_v3_send_leave(text_input->input);
				relay_disable_text_input(relay, text_input->input);
			} else {
				continue;
			}
		}
		if (surface == NULL) {
			continue;
		}
		if (wl_resource_get_client(text_input->input->resource) !=
				wl_resource_get_client(surface->resource)) {
			continue;
		}
		if (relay->input_method != NULL) {
			wlr_text_input_v3_send_enter(text_input->input, surface);
			if (text_input->input->current_enabled &&
					!relay->input_method->active) {
				wlr_input_method_v2_send_activate(relay->input_method);
				relay_send_im_state(relay, text_input->input);
			}
		} else {
			text_input_set_pending(text_input, surface);
		}
	}
	relay_update_popups(relay);
}

bool kx_text_input_handle_key(struct kx_server *server, struct wlr_keyboard *keyboard,
		uint32_t time, uint32_t keycode, uint32_t state) {
	if (server == NULL || server->text_input == NULL || keyboard == NULL) {
		return false;
	}
	struct kx_text_input_relay *relay =
		(struct kx_text_input_relay *)server->text_input;
	if (relay->input_method == NULL ||
			relay->input_method->keyboard_grab == NULL) {
		return false;
	}
	struct wlr_input_method_keyboard_grab_v2 *grab =
		relay->input_method->keyboard_grab;
	struct wlr_virtual_keyboard_v1 *virtual_keyboard =
		wlr_input_device_get_virtual_keyboard(&keyboard->base);
	if (virtual_keyboard != NULL &&
			wl_resource_get_client(virtual_keyboard->resource) ==
				wl_resource_get_client(grab->resource)) {
		return false;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	wlr_input_method_keyboard_grab_v2_send_key(grab, time, keycode, state);
	return true;
}

bool kx_text_input_handle_modifiers(struct kx_server *server,
		struct wlr_keyboard *keyboard,
		struct wlr_keyboard_modifiers *modifiers) {
	if (server == NULL || server->text_input == NULL || keyboard == NULL) {
		return false;
	}
	struct kx_text_input_relay *relay =
		(struct kx_text_input_relay *)server->text_input;
	if (relay->input_method == NULL ||
			relay->input_method->keyboard_grab == NULL) {
		return false;
	}
	struct wlr_input_method_keyboard_grab_v2 *grab =
		relay->input_method->keyboard_grab;
	struct wlr_virtual_keyboard_v1 *virtual_keyboard =
		wlr_input_device_get_virtual_keyboard(&keyboard->base);
	if (virtual_keyboard != NULL &&
			wl_resource_get_client(virtual_keyboard->resource) ==
				wl_resource_get_client(grab->resource)) {
		return false;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	wlr_input_method_keyboard_grab_v2_send_modifiers(grab, modifiers);
	return true;
}

void kx_text_input_refresh(struct kx_server *server) {
	if (server == NULL || server->text_input == NULL) {
		return;
	}
	relay_update_popups(
		(struct kx_text_input_relay *)server->text_input);
}

void kx_text_input_get_state(struct kx_server *server,
		struct kx_ime_state *state) {
	if (state == NULL) {
		return;
	}
	memset(state, 0, sizeof(*state));
	if (server == NULL || server->text_input == NULL) {
		return;
	}
	struct kx_text_input_relay *relay =
		(struct kx_text_input_relay *)server->text_input;
	state->manager = relay->text_input_manager != NULL;
	state->method = relay->input_method != NULL;
	struct kx_text_input *text_input;
	wl_list_for_each(text_input, &relay->text_inputs, link) {
		state->text_inputs++;
		if (text_input->input->current_enabled &&
				text_input->input->focused_surface != NULL) {
			state->active = true;
		}
	}
	struct kx_text_popup *popup;
	wl_list_for_each(popup, &relay->popups, link) {
		state->popups++;
	}
}

struct kx_text_input *kx_text_input_create(struct kx_server *server) {
	if (server == NULL) {
		return NULL;
	}
	struct kx_text_input_relay *relay = calloc(1, sizeof(*relay));
	if (relay == NULL) {
		return NULL;
	}
	relay->server = server;
	wl_list_init(&relay->text_inputs);
	wl_list_init(&relay->popups);
	wl_list_init(&relay->grab_destroy.link);
	relay->grab_destroy.notify = handle_grab_destroy;

	relay->text_input_manager =
		wlr_text_input_manager_v3_create(server->display);
	relay->input_method_manager =
		wlr_input_method_manager_v2_create(server->display);
	if (relay->text_input_manager == NULL ||
			relay->input_method_manager == NULL) {
		free(relay);
		return NULL;
	}

	relay->new_text_input.notify = handle_new_text_input;
	wl_signal_add(&relay->text_input_manager->events.new_text_input,
		&relay->new_text_input);
	relay->new_input_method.notify = handle_new_input_method;
	wl_signal_add(&relay->input_method_manager->events.new_input_method,
		&relay->new_input_method);
	return (struct kx_text_input *)relay;
}

void kx_text_input_destroy(struct kx_text_input *text_input) {
	if (text_input == NULL) {
		return;
	}
	struct kx_text_input_relay *relay =
		(struct kx_text_input_relay *)text_input;
	struct kx_text_input *item;
	struct kx_text_input *temporary;
	wl_list_for_each_safe(item, temporary, &relay->text_inputs, link) {
		handle_text_input_destroy(&item->destroy, NULL);
	}
	struct kx_text_popup *popup;
	struct kx_text_popup *popup_temporary;
	wl_list_for_each_safe(popup, popup_temporary, &relay->popups, link) {
		handle_popup_destroy(&popup->destroy, NULL);
	}
	free(relay);
}
