#include "ui_internal.h"

#include "keynux/core.h"
#include "keynux/library.h"
#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/text_input.h"
#include "keynux/view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <wlr/types/wlr_cursor.h>

static bool ui_initialized;

static uint32_t tick_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void kx_ui_init(const char *font_path) {
	if (ui_initialized) {
		return;
	}
	ui_initialized = true;
	lv_init();
	lv_tick_set_cb(tick_ms);
	kx_theme_init(font_path);
}

static void ui_flush_cb(lv_display_t *display, const lv_area_t *area,
		uint8_t *px_map) {
	struct kx_ui *ui = lv_display_get_user_data(display);
	if (ui == NULL) {
		lv_display_flush_ready(display);
		return;
	}
	struct kx_ui_surface *surface = display == ui->bar_display
		? ui->bar_surface : ui->overlay_surface;
	(void)px_map;
	if (surface == NULL) {
		lv_display_flush_ready(display);
		return;
	}
	/* LVGL 直接绘制到 surface->pixels，flush 只需记录脏区。 */
	kx_ui_surface_damage(surface, area->x1, area->y1, area->x2, area->y2);
	lv_display_flush_ready(display);
}

static void pointer_read(lv_indev_t *indev, lv_indev_data_t *data) {
	struct kx_ui *ui = lv_indev_get_user_data(indev);
	if (ui == NULL || (!ui->launcher_open && !ui->home_visible &&
			!ui->settings_open && !ui->appmgr_open &&
			!ui->services_open && !ui->power_open)) {
		data->state = LV_INDEV_STATE_RELEASED;
		return;
	}
	double x = ui->server->cursor->x - ui->output->x;
	double y = ui->server->cursor->y - ui->output->y - KX_UI_BAR_HEIGHT;
	if (x < 0 || y < 0 || x >= ui->width || y >= ui->content_height) {
		data->state = LV_INDEV_STATE_RELEASED;
		return;
	}
	data->point.x = (int32_t)x;
	data->point.y = (int32_t)y;
	data->state = ui->pointer_down ? LV_INDEV_STATE_PRESSED
		: LV_INDEV_STATE_RELEASED;
}

static lv_display_t *create_display(struct kx_ui *ui, int width, int height,
		struct kx_ui_surface *surface) {
	lv_display_t *display = lv_display_create(width, height);
	if (display == NULL) {
		return NULL;
	}
	uint32_t *draw_buffer = kx_ui_surface_pixels(surface);
	if (draw_buffer == NULL) {
		lv_display_delete(display);
		return NULL;
	}
	size_t bytes = (size_t)width * (size_t)height * sizeof(uint32_t);
	lv_display_set_color_format(display, LV_COLOR_FORMAT_ARGB8888);
	lv_display_set_buffers(display, draw_buffer, NULL, (uint32_t)bytes,
		LV_DISPLAY_RENDER_MODE_FULL);
	lv_display_set_flush_cb(display, ui_flush_cb);
	lv_display_set_user_data(display, ui);
	return display;
}

static void destroy_ui_surfaces(struct kx_ui *ui) {
	kx_ui_services_destroy(ui);
	kx_ui_appmgr_destroy(ui);
	if (ui->pointer != NULL) {
		lv_indev_delete(ui->pointer);
		ui->pointer = NULL;
	}
	if (ui->group != NULL) {
		lv_group_delete(ui->group);
		ui->group = NULL;
	}
	if (ui->settings_group != NULL) {
		lv_group_delete(ui->settings_group);
		ui->settings_group = NULL;
	}
	if (ui->services_group != NULL) {
		lv_group_delete(ui->services_group);
		ui->services_group = NULL;
	}
	if (ui->power_group != NULL) {
		lv_group_delete(ui->power_group);
		ui->power_group = NULL;
	}
	if (ui->bar_display != NULL) {
		lv_display_delete(ui->bar_display);
		ui->bar_display = NULL;
	}
	if (ui->overlay_display != NULL) {
		lv_display_delete(ui->overlay_display);
		ui->overlay_display = NULL;
	}
	/* 先销毁子节点，再销毁场景树，避免重复释放 scene 节点。 */
	kx_ui_surface_destroy(ui->bar_surface);
	kx_ui_surface_destroy(ui->overlay_surface);
	ui->bar_surface = NULL;
	ui->overlay_surface = NULL;
	if (ui->tree != NULL) {
		wlr_scene_node_destroy(&ui->tree->node);
		ui->tree = NULL;
	}
	ui->bar_signature_valid = false;
	ui->launcher_signature_valid = false;
	ui->card_count = 0;
	for (int i = 0; i < KX_UI_PAGE_SIZE; i++) {
		ui->cards[i] = NULL;
	}
	ui->bar_root = NULL;
	ui->overlay_root = NULL;
	ui->home = NULL;
	ui->launcher = NULL;
	ui->launcher_grid = NULL;
	ui->launcher_hint = NULL;
	ui->settings = NULL;
	ui->settings_list = NULL;
	for (int i = 0; i < KX_UI_SETTINGS_ROWS; i++) {
		ui->settings_rows[i] = NULL;
		ui->settings_values[i] = NULL;
	}
	ui->power = NULL;
	ui->power_list = NULL;
	ui->power_detail = NULL;
	for (int i = 0; i < KX_UI_POWER_ROWS; i++) {
		ui->power_rows[i] = NULL;
		ui->power_values[i] = NULL;
	}
	ui->tabs = NULL;
	ui->clock = NULL;
	ui->status = NULL;
	ui->sys = NULL;
	ui->battery = NULL;
}

static bool build_ui(struct kx_ui *ui) {
	ui->tree = wlr_scene_tree_create(ui->server->overlay_tree);
	if (ui->tree == NULL) {
		return false;
	}
	wlr_scene_node_set_position(&ui->tree->node, ui->output->x,
		ui->output->y);

	ui->bar_surface = kx_ui_surface_create(ui->tree, ui->width,
		KX_UI_BAR_HEIGHT, 0, 0);
	ui->overlay_surface = kx_ui_surface_create(ui->tree, ui->width,
		ui->content_height, 0, KX_UI_BAR_HEIGHT);
	if (ui->bar_surface == NULL || ui->overlay_surface == NULL) {
		return false;
	}

	ui->bar_display = create_display(ui, ui->width, KX_UI_BAR_HEIGHT,
		ui->bar_surface);
	ui->overlay_display = create_display(ui, ui->width, ui->content_height,
		ui->overlay_surface);
	if (ui->bar_display == NULL || ui->overlay_display == NULL) {
		return false;
	}

	lv_display_t *previous = lv_display_get_default();
	lv_display_set_default(ui->bar_display);
	kx_ui_bar_build(ui);
	lv_screen_load(ui->bar_root);
	lv_display_set_default(ui->overlay_display);
	kx_ui_overlay_build(ui);
	lv_screen_load(ui->overlay_root);

	ui->pointer = lv_indev_create();
	lv_indev_set_type(ui->pointer, LV_INDEV_TYPE_POINTER);
	lv_indev_set_display(ui->pointer, ui->overlay_display);
	lv_indev_set_read_cb(ui->pointer, pointer_read);
	lv_indev_set_user_data(ui->pointer, ui);
	lv_indev_set_group(ui->pointer, ui->power_open
		? ui->power_group : (ui->services_open
			? ui->services_group : (ui->settings_open
				? ui->settings_group : ui->group)));
	lv_display_set_default(previous);
	return true;
}

static void select_fonts(struct kx_ui *ui) {
	ui->hd = ui->height >= 600;
	ui->font_body = ui->hd ? kx_font_body_hd : kx_font_body;
	ui->font_small = ui->hd ? kx_font_small_hd : kx_font_small;
	ui->font_title = ui->hd ? kx_font_title_hd : kx_font_title;
	ui->font_hero = ui->hd ? kx_font_hero_hd : kx_font_hero;
}

struct kx_ui *kx_ui_create(struct kx_server *server,
		struct kx_output *output) {
	struct kx_ui *ui = calloc(1, sizeof(*ui));
	if (ui == NULL) {
		return NULL;
	}
	ui->server = server;
	ui->output = output;
	ui->width = output->width > 0 ? output->width : 640;
	ui->height = output->height > 0 ? output->height : 480;
	ui->content_height = ui->height - KX_UI_BAR_HEIGHT;
	if (ui->content_height < 1) ui->content_height = 1;
	select_fonts(ui);
	ui->page = 0;
	ui->focus = 0;

	if (!build_ui(ui)) {
		destroy_ui_surfaces(ui);
		free(ui);
		return NULL;
	}
	kx_ui_update(ui);
	return ui;
}

void kx_ui_destroy(struct kx_ui *ui) {
	if (ui == NULL) {
		return;
	}
	destroy_ui_surfaces(ui);
	free(ui);
}

void kx_ui_update(struct kx_ui *ui) {
	if (ui == NULL || ui->output == NULL) {
		return;
	}
	int width = ui->output->width > 0 ? ui->output->width : 640;
	int height = ui->output->height > 0 ? ui->output->height : 480;
	if (width != ui->width || height != ui->height) {
		/* 输出尺寸变化时重建整个界面层，避免保留旧坐标。 */
		bool launcher_open = ui->launcher_open;
		bool settings_open = ui->settings_open;
		bool appmgr_open = ui->appmgr_open;
		bool services_open = ui->services_open;
		bool power_open = ui->power_open;
		destroy_ui_surfaces(ui);
		ui->width = width;
		ui->height = height;
		ui->content_height = height - KX_UI_BAR_HEIGHT;
		if (ui->content_height < 1) ui->content_height = 1;
		select_fonts(ui);
		ui->launcher_open = launcher_open;
		ui->settings_open = settings_open;
		ui->appmgr_open = appmgr_open;
		ui->services_open = services_open;
		ui->power_open = power_open;
		if (!build_ui(ui)) {
			return;
		}
	}
	if (ui->tree != NULL) {
		wlr_scene_node_set_position(&ui->tree->node, ui->output->x,
			ui->output->y);
	}
	if (ui->game_mode) {
		kx_ui_surface_set_visible(ui->bar_surface, false);
		kx_ui_surface_set_visible(ui->overlay_surface, false);
		return;
	}
	kx_ui_bar_update(ui);
	kx_ui_overlay_update(ui);
}

void kx_ui_update_all(struct kx_server *server) {
	struct kx_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		kx_ui_update(output->ui);
	}

	/* 启动器、设置、电源菜单与首页接管键盘时，暂停文本输入，
	 * 避免输入法继续持有键盘焦点；关闭后恢复到活动窗口。 */
	bool overlay = kx_ui_captures_keyboard(server);
	struct wlr_surface *surface = (!overlay && server->active != NULL)
		? server->active->surface : NULL;
	kx_text_input_set_focus(server, surface);
}

void kx_ui_tick(struct kx_server *server) {
	lv_timer_handler();
	char notice[80];
	if (kx_power_take_notice(server->power, notice, sizeof(notice))) {
		kx_ui_toast(server, notice);
	}
	struct kx_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		struct kx_ui *ui = output->ui;
		if (ui == NULL) continue;
		if (ui->game_mode) continue;
		kx_ui_bar_clock(ui);
		kx_ui_bar_system(ui);
		kx_ui_appmgr_poll(ui);
		kx_ui_services_poll(ui);
		if (ui->power_open) {
			uint64_t now = tick_ms();
			if (now - ui->power_last_ms >= 1000) {
				ui->power_last_ms = now;
				kx_ui_power_update(ui);
			}
		}
		if (ui->toast_until != 0 &&
				(uint64_t)tick_ms() >= ui->toast_until) {
			ui->toast_until = 0;
			lv_label_set_text(ui->status, "");
		}
		if (ui->bar_surface != NULL) kx_ui_surface_commit(ui->bar_surface);
		if (ui->overlay_surface != NULL) {
			kx_ui_surface_commit(ui->overlay_surface);
		}
	}
}

void kx_ui_flush(struct kx_server *server) {
	struct kx_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		struct kx_ui *ui = output->ui;
		if (ui == NULL) continue;
		if (ui->game_mode) continue;
		if (ui->bar_display != NULL) lv_refr_now(ui->bar_display);
		if (ui->overlay_display != NULL) lv_refr_now(ui->overlay_display);
		if (ui->bar_surface != NULL) kx_ui_surface_commit(ui->bar_surface);
		if (ui->overlay_surface != NULL) kx_ui_surface_commit(ui->overlay_surface);
	}
}

void kx_ui_set_game_mode(struct kx_ui *ui, bool enabled) {
	if (ui == NULL || ui->game_mode == enabled) {
		return;
	}
	ui->game_mode = enabled;
	if (enabled) {
		ui->launcher_open = false;
		ui->settings_open = false;
		ui->appmgr_open = false;
		ui->services_open = false;
		ui->power_open = false;
		ui->home_visible = false;
		ui->pointer_down = false;
		ui->toast_until = 0;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
		if (ui->bar_surface != NULL) {
			kx_ui_surface_set_visible(ui->bar_surface, false);
		}
		if (ui->overlay_surface != NULL) {
			kx_ui_surface_set_visible(ui->overlay_surface, false);
		}
		return;
	}
	if (ui->bar_surface != NULL) {
		kx_ui_surface_set_visible(ui->bar_surface, true);
	}
	kx_ui_update(ui);
}

void kx_ui_toast(struct kx_server *server, const char *text) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL || text == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return;
	}
	snprintf(ui->toast, sizeof(ui->toast), "%s", text);
	ui->toast_until = (uint64_t)tick_ms() + 2000;
	if (ui->status != NULL) {
		lv_label_set_text(ui->status, text);
	}
}

struct kx_ui *kx_ui_for_output(struct kx_output *output) {
	return output != NULL ? output->ui : NULL;
}

bool kx_ui_launcher_is_open(struct kx_server *server) {
	struct kx_output *output = server->focused_output;
	return output != NULL && output->ui != NULL &&
		output->ui->launcher_open && !output->ui->game_mode;
}

bool kx_ui_captures_keyboard(struct kx_server *server) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL ||
			output->ui->game_mode) {
		return false;
	}
	struct kx_ui *ui = output->ui;
	return ui->launcher_open || ui->settings_open || ui->appmgr_open ||
		ui->services_open || ui->power_open || ui->home_visible;
}

void kx_ui_launcher_toggle(struct kx_server *server) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return;
	}
	if (ui->settings_open) {
		ui->settings_open = false;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	if (ui->appmgr_open) {
		ui->appmgr_open = false;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	if (ui->services_open) {
		ui->services_open = false;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	if (ui->power_open) {
		ui->power_open = false;
		ui->power_confirm = -1;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	ui->launcher_open = !ui->launcher_open;
	if (ui->launcher_open) {
		ui->launcher_mode = KX_LAUNCHER_APPS;
		ui->page = 0;
		ui->focus = 0;
		ui->launcher_signature_valid = false;
		ui->games_signature_valid = false;
	}
	kx_ui_update_all(server);
}

void kx_ui_launcher_show(struct kx_server *server, bool games) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return;
	}
	if (ui->power_open) {
		ui->power_open = false;
		ui->power_confirm = -1;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	if (ui->appmgr_open) {
		ui->appmgr_open = false;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	if (ui->services_open) {
		ui->services_open = false;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	bool mode_changed = ui->launcher_mode !=
		(games ? KX_LAUNCHER_GAMES : KX_LAUNCHER_APPS);
	ui->launcher_open = true;
	ui->launcher_mode = games ? KX_LAUNCHER_GAMES : KX_LAUNCHER_APPS;
	if (mode_changed || ui->page != 0 || ui->focus != 0) {
		ui->page = 0;
		ui->focus = 0;
		ui->launcher_signature_valid = false;
		ui->games_signature_valid = false;
	}
	kx_ui_update_all(server);
}

void kx_ui_get_launcher_state(struct kx_server *server,
		struct kx_ui_launcher_state *state) {
	if (state == NULL) {
		return;
	}
	state->open = false;
	state->page = 0;
	state->focus = 0;
	state->count = 0;
	state->total = 0;
	state->pages = 0;
	state->games = false;
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return;
	}
	state->open = ui->launcher_open;
	state->page = ui->page;
	state->focus = ui->focus;
	state->count = ui->card_count;
	state->games = ui->launcher_mode == KX_LAUNCHER_GAMES;
	int total = state->games ? kx_games_get()->count : kx_apps_get()->count;
	state->total = total;
	state->pages = (total + KX_UI_PAGE_SIZE - 1) / KX_UI_PAGE_SIZE;
	if (state->pages < 1) {
		state->pages = 1;
	}
}

void kx_ui_launcher_reload(struct kx_server *server) {
	kx_apps_reload();
	kx_games_reload();
	struct kx_output *output = server->focused_output;
	if (output != NULL && output->ui != NULL) {
		output->ui->page = 0;
		output->ui->focus = 0;
		output->ui->launcher_signature_valid = false;
		output->ui->games_signature_valid = false;
	}
	kx_ui_update_all(server);
}

bool kx_ui_handle_button(struct kx_server *server, enum kx_btn button,
		bool pressed) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return false;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return false;
	}
	if (ui->power_open) {
		return kx_ui_power_key(ui, button, pressed);
	}
	if (ui->appmgr_open) {
		return kx_ui_appmgr_key(ui, button, pressed);
	}
	if (ui->services_open) {
		return kx_ui_services_key(ui, button, pressed);
	}
	if (ui->settings_open) {
		return kx_ui_settings_key(ui, button, pressed);
	}
	if (ui->launcher_open) {
		return kx_ui_overlay_key(ui, button, pressed);
	}
	if (output->view_count == 0 && pressed) {
		if (button == KX_BTN_X) {
			kx_ui_launcher_show(server, true);
			return true;
		}
		if (button == KX_BTN_A || button == KX_BTN_Y) {
			kx_ui_launcher_show(server, false);
			return true;
		}
	}
	return false;
}

bool kx_ui_pointer_contains(struct kx_server *server, double x, double y) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return false;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return false;
	}
	if (!ui->launcher_open && !ui->home_visible && !ui->settings_open &&
			!ui->appmgr_open && !ui->services_open &&
			!ui->power_open) {
		return false;
	}
	return x >= output->x && x < output->x + output->width &&
		y >= output->y + KX_UI_BAR_HEIGHT &&
		y < output->y + output->height;
}

bool kx_ui_pointer_button(struct kx_server *server, bool pressed) {
	struct kx_ui *ui = server->focused_output != NULL
		? server->focused_output->ui : NULL;
	if (ui == NULL || ui->game_mode) {
		return false;
	}
	if (!pressed && ui != NULL && ui->pointer_down) {
		ui->pointer_down = false;
		return true;
	}
	if (!kx_ui_pointer_contains(server, server->cursor->x,
			server->cursor->y)) {
		return false;
	}
	ui->pointer_down = pressed;
	return true;
}
