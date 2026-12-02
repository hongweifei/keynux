#include "ui_internal.h"

#include "keynux/output.h"
#include "keynux/focus.h"
#include "keynux/library.h"
#include "keynux/view.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define COLOR_BG 0x0a101b
#define COLOR_PANEL 0x121c2c
#define COLOR_PANEL_2 0x172338
#define COLOR_LINE 0x26344a
#define COLOR_TEXT 0xf2f6fc
#define COLOR_MUTED 0x91a0b8
#define COLOR_ACCENT 0x5b9cff
#define COLOR_GAME 0x6ee7b7

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t len) {
	const unsigned char *bytes = data;
	for (size_t i = 0; i < len; i++) {
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

static void first_glyph(const char *text, char out[8]) {
	memset(out, 0, 8);
	if (text == NULL || text[0] == '\0') {
		return;
	}
	unsigned char c = (unsigned char)text[0];
	size_t len = 1;
	if ((c & 0xe0) == 0xc0) len = 2;
	else if ((c & 0xf0) == 0xe0) len = 3;
	else if ((c & 0xf8) == 0xf0) len = 4;
	memcpy(out, text, len);
}

static uint64_t launcher_signature(struct kx_ui *ui,
		struct kx_app_list *list, int first) {
	uint64_t hash = 1469598103934665603ull;
	hash = hash_bytes(hash, &ui->page, sizeof(ui->page));
	hash = hash_bytes(hash, &list->count, sizeof(list->count));
	for (int slot = 0; slot < KX_UI_PAGE_SIZE; slot++) {
		int index = first + slot;
		if (index >= list->count) break;
		struct kx_app *app = &list->apps[index];
		const unsigned char separator = 0;
		hash = hash_bytes(hash, app->name, strlen(app->name));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, app->comment, strlen(app->comment));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, app->exec, strlen(app->exec));
		hash = hash_bytes(hash, &separator, 1);
	}
	return hash;
}

static uint64_t games_signature(struct kx_ui *ui,
		struct kx_game_list *list, int first) {
	uint64_t hash = 1469598103934665603ull;
	hash = hash_bytes(hash, &ui->page, sizeof(ui->page));
	hash = hash_bytes(hash, &list->count, sizeof(list->count));
	for (int slot = 0; slot < KX_UI_PAGE_SIZE; slot++) {
		int index = first + slot;
		if (index >= list->count) break;
		struct kx_game *game = &list->games[index];
		const unsigned char separator = 0;
		hash = hash_bytes(hash, game->title, strlen(game->title));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, game->system, strlen(game->system));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, game->core, strlen(game->core));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, game->path, strlen(game->path));
		hash = hash_bytes(hash, &separator, 1);
		hash = hash_bytes(hash, &game->core_available,
			sizeof(game->core_available));
	}
	return hash;
}

static void load_screen(lv_display_t *display, lv_obj_t *screen) {
	lv_display_t *previous = lv_display_get_default();
	lv_display_set_default(display);
	lv_screen_load(screen);
	lv_display_set_default(previous);
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, lv_font_t *font,
		uint32_t color) {
	lv_obj_t *item = lv_label_create(parent);
	lv_label_set_text(item, text);
	lv_obj_set_style_text_font(item, font, 0);
	lv_obj_set_style_text_color(item, lv_color_hex(color), 0);
	return item;
}

static void build_home(struct kx_ui *ui) {
	ui->home = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(ui->home);
	lv_obj_set_size(ui->home, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(ui->home, lv_color_hex(COLOR_BG), 0);
	lv_obj_set_style_bg_grad_color(ui->home, lv_color_hex(0x101d33), 0);
	lv_obj_set_style_bg_grad_dir(ui->home, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(ui->home, LV_OPA_COVER, 0);
	lv_obj_set_flex_flow(ui->home, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(ui->home, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_all(ui->home, ui->hd ? 28 : 18, 0);
	lv_obj_set_style_pad_row(ui->home, ui->hd ? 12 : 8, 0);

	lv_obj_t *mark = label(ui->home, "KEYNUX", ui->font_small, COLOR_ACCENT);
	lv_obj_set_style_text_letter_space(mark, 2, 0);

	lv_obj_t *accent = lv_obj_create(ui->home);
	lv_obj_remove_style_all(accent);
	lv_obj_set_size(accent, ui->hd ? 40 : 28, 2);
	lv_obj_set_style_bg_color(accent, lv_color_hex(COLOR_ACCENT), 0);
	lv_obj_set_style_bg_opa(accent, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(accent, 1, 0);
	lv_obj_set_style_margin_top(accent, 2, 0);
	lv_obj_set_style_margin_bottom(accent, 2, 0);

	lv_obj_t *title = label(ui->home, "Keynux", ui->font_hero, COLOR_TEXT);
	lv_obj_set_style_text_letter_space(title, -1, 0);

	label(ui->home, "掌上 Linux 工作台", ui->font_body, COLOR_MUTED);

	lv_obj_t *card = lv_obj_create(ui->home);
	lv_obj_remove_style_all(card);
	lv_obj_set_width(card, LV_PCT(ui->hd ? 62 : 76));
	lv_obj_set_height(card, ui->hd ? 96 : 66);
	lv_obj_set_style_bg_color(card, lv_color_hex(COLOR_PANEL), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(card, ui->hd ? 14 : 10, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, lv_color_hex(COLOR_LINE), 0);
	lv_obj_set_style_pad_all(card, ui->hd ? 16 : 12, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
	label(card, "按 L1 + Y 打开启动器", ui->font_body, COLOR_TEXT);
	label(card, "X 打开游戏库 · L1 + X 切换缩放", ui->font_small,
		COLOR_MUTED);

	lv_obj_t *footer = label(ui->home, "", ui->font_small, COLOR_MUTED);
	lv_label_set_text_fmt(footer, "%d × %d  ·  单窗口工作区", ui->width,
		ui->height);
}

static void card_clicked(lv_event_t *event) {
	struct kx_ui *ui = lv_event_get_user_data(event);
	lv_obj_t *card = lv_event_get_target(event);
	int index = (int)(intptr_t)lv_obj_get_user_data(card);
	if (index >= 0 && index < ui->card_count) {
		ui->focus = index;
		kx_ui_overlay_launch(ui);
	}
}

static void build_card(struct kx_ui *ui, int slot, const char *title,
		const char *subtitle, bool game, int card_width, int card_height) {
	lv_obj_t *card = lv_obj_create(ui->launcher_grid);
	lv_obj_set_size(card, card_width, card_height);
	lv_obj_set_style_bg_color(card, lv_color_hex(COLOR_PANEL), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(card, ui->hd ? 14 : 10, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, lv_color_hex(COLOR_LINE), 0);
	lv_obj_set_style_border_color(card, lv_color_hex(COLOR_ACCENT),
		LV_STATE_FOCUSED);
	lv_obj_set_style_border_width(card, 2, LV_STATE_FOCUSED);
	lv_obj_set_style_bg_color(card, lv_color_hex(COLOR_PANEL_2),
		LV_STATE_FOCUSED);
	lv_obj_set_style_pad_all(card, ui->hd ? 16 : 10, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(card, ui->hd ? 8 : 4, 0);
	lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_user_data(card, (void *)(intptr_t)slot);
	lv_obj_add_event_cb(card, card_clicked, LV_EVENT_CLICKED, ui);

	uint32_t accent = game ? COLOR_GAME : COLOR_ACCENT;
	lv_obj_t *badge = lv_obj_create(card);
	lv_obj_remove_style_all(badge);
	lv_obj_set_size(badge, ui->hd ? 40 : 28, ui->hd ? 40 : 28);
	lv_obj_set_style_radius(badge, ui->hd ? 12 : 8, 0);
	lv_obj_set_style_bg_color(badge, lv_color_hex(accent), 0);
	lv_obj_set_style_bg_opa(badge, LV_OPA_20, 0);
	lv_obj_set_style_border_width(badge, 1, 0);
	lv_obj_set_style_border_color(badge, lv_color_hex(accent), 0);
	lv_obj_set_style_border_opa(badge, LV_OPA_40, 0);
	lv_obj_remove_flag(badge, LV_OBJ_FLAG_SCROLLABLE);

	char glyph[8];
	first_glyph(title, glyph);
	lv_obj_t *mark = label(badge, glyph, ui->hd ? ui->font_title : ui->font_body,
		accent);
	lv_obj_center(mark);

	lv_obj_t *name = lv_label_create(card);
	lv_label_set_text(name, title);
	lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
	lv_obj_set_width(name, card_width - 20);
	lv_obj_set_style_text_font(name, ui->font_body, 0);
	lv_obj_set_style_text_color(name, lv_color_hex(COLOR_TEXT), 0);
	lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);

	lv_obj_t *comment = lv_label_create(card);
	lv_label_set_text(comment, subtitle);
	lv_label_set_long_mode(comment, LV_LABEL_LONG_DOT);
	lv_obj_set_width(comment, card_width - 20);
	lv_obj_set_style_text_font(comment, ui->font_small, 0);
	lv_obj_set_style_text_color(comment, lv_color_hex(COLOR_MUTED), 0);
	lv_obj_set_style_text_align(comment, LV_TEXT_ALIGN_CENTER, 0);

	ui->cards[slot] = card;
	ui->card_count++;
	if (ui->group != NULL) {
		lv_group_add_obj(ui->group, card);
	}
}

static void build_launcher(struct kx_ui *ui) {
	ui->launcher = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(ui->launcher);
	lv_obj_set_size(ui->launcher, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(ui->launcher, lv_color_hex(COLOR_BG), 0);
	lv_obj_set_style_bg_opa(ui->launcher, LV_OPA_COVER, 0);
	lv_obj_set_flex_flow(ui->launcher, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(ui->launcher, ui->hd ? 24 : 16, 0);
	lv_obj_set_style_pad_row(ui->launcher, ui->hd ? 12 : 8, 0);
	lv_obj_remove_flag(ui->launcher, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *head = lv_obj_create(ui->launcher);
	lv_obj_remove_style_all(head);
	lv_obj_set_width(head, LV_PCT(100));
	lv_obj_set_height(head, ui->hd ? 40 : 28);
	lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_border_width(head, 1, 0);
	lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(head, lv_color_hex(COLOR_LINE), 0);
	ui->launcher_title = label(head, "应用", ui->font_title, COLOR_TEXT);
	ui->launcher_hint = label(head, "", ui->font_small, COLOR_MUTED);

	ui->launcher_grid = lv_obj_create(ui->launcher);
	lv_obj_remove_style_all(ui->launcher_grid);
	lv_obj_set_width(ui->launcher_grid, LV_PCT(100));
	lv_obj_set_flex_grow(ui->launcher_grid, 1);
	lv_obj_set_flex_flow(ui->launcher_grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(ui->launcher_grid, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(ui->launcher_grid, ui->hd ? 14 : 10, 0);
	lv_obj_set_style_pad_row(ui->launcher_grid, ui->hd ? 14 : 10, 0);
	lv_obj_remove_flag(ui->launcher_grid, LV_OBJ_FLAG_SCROLLABLE);

	ui->launcher_footer = label(ui->launcher,
		"A 启动  B 返回  X 游戏库  L1/R1 翻页", ui->font_small,
		COLOR_MUTED);
	lv_obj_set_style_pad_top(ui->launcher_footer, 2, 0);
}

void kx_ui_overlay_build(struct kx_ui *ui) {
	ui->overlay_root = lv_obj_create(NULL);
	lv_obj_remove_style_all(ui->overlay_root);
	lv_obj_set_size(ui->overlay_root, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(ui->overlay_root, lv_color_hex(COLOR_BG), 0);
	lv_obj_set_style_bg_opa(ui->overlay_root, LV_OPA_COVER, 0);
	lv_obj_remove_flag(ui->overlay_root, LV_OBJ_FLAG_SCROLLABLE);

	ui->group = lv_group_create();
	lv_group_set_wrap(ui->group, true);
	ui->settings_group = lv_group_create();
	lv_group_set_wrap(ui->settings_group, false);
	ui->power_group = lv_group_create();
	lv_group_set_wrap(ui->power_group, false);

	build_home(ui);
	build_launcher(ui);
	kx_ui_settings_build(ui);
	kx_ui_power_build(ui);
	kx_ui_appmgr_build(ui);
	kx_ui_services_build(ui);
	load_screen(ui->overlay_display, ui->overlay_root);
}

static void update_launcher_chrome(struct kx_ui *ui) {
	bool games = ui->launcher_mode == KX_LAUNCHER_GAMES;
	if (ui->launcher_title != NULL) {
		lv_label_set_text(ui->launcher_title, games ? "游戏" : "应用");
	}
	if (ui->launcher_footer != NULL) {
		lv_label_set_text(ui->launcher_footer, games
			? "A 启动  B 返回  X 应用  L1/R1 翻页"
			: "A 启动  B 返回  X 游戏库  L1/R1 翻页");
	}
}

void kx_ui_overlay_update(struct kx_ui *ui) {
	if (ui->overlay_root == NULL) {
		return;
	}
	if (ui->game_mode) {
		ui->home_visible = false;
		ui->launcher_open = false;
		ui->settings_open = false;
		ui->appmgr_open = false;
		ui->services_open = false;
		ui->power_open = false;
		kx_ui_appmgr_hide(ui);
		kx_ui_services_hide(ui);
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
		if (ui->power != NULL) {
			lv_obj_add_flag(ui->power, LV_OBJ_FLAG_HIDDEN);
		}
		kx_ui_surface_set_visible(ui->overlay_surface, false);
		return;
	}

	if (ui->power_open) {
		ui->home_visible = false;
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
		kx_ui_appmgr_hide(ui);
		kx_ui_services_hide(ui);
		lv_obj_remove_flag(ui->power, LV_OBJ_FLAG_HIDDEN);
		kx_ui_surface_set_visible(ui->overlay_surface, true);
		kx_ui_power_update(ui);
		return;
	}
	if (ui->power != NULL) {
		lv_obj_add_flag(ui->power, LV_OBJ_FLAG_HIDDEN);
	}

	bool games_mode = ui->launcher_mode == KX_LAUNCHER_GAMES;
	struct kx_app_list *apps = games_mode ? NULL : kx_apps_get();
	struct kx_game_list *games = games_mode ? kx_games_get() : NULL;
	int total = games_mode ? games->count : apps->count;
	int pages = (total + KX_UI_PAGE_SIZE - 1) / KX_UI_PAGE_SIZE;
	if (pages < 1) pages = 1;
	if (ui->page >= pages) ui->page = pages - 1;
	if (ui->page < 0) ui->page = 0;

	bool show_services = ui->services_open;
	bool show_appmgr = ui->appmgr_open && !show_services;
	bool show_settings = ui->settings_open && !show_appmgr &&
		!show_services;
	bool show_launcher = ui->launcher_open && !show_settings &&
		!show_appmgr && !show_services;
	bool show_home = !show_appmgr && !show_settings && !show_services &&
		!show_launcher && ui->output->view_count == 0;

	if (show_services) {
		kx_ui_services_visible(ui, true);
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
		kx_ui_appmgr_hide(ui);
		kx_ui_services_update(ui);
	} else {
		kx_ui_services_hide(ui);
	}
	if (show_appmgr) {
		kx_ui_appmgr_visible(ui, true);
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
		kx_ui_appmgr_update(ui);
	} else {
		kx_ui_appmgr_hide(ui);
	}
	if (show_settings) {
		lv_obj_remove_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		kx_ui_services_hide(ui);
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
	} else if (show_launcher) {
		lv_obj_remove_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		update_launcher_chrome(ui);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
	} else if (show_home) {
		lv_obj_remove_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
	} else {
		lv_obj_add_flag(ui->home, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(ui->launcher, LV_OBJ_FLAG_HIDDEN);
		if (ui->settings != NULL) {
			lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
		}
	}

	ui->home_visible = show_home;
	kx_ui_surface_set_visible(ui->overlay_surface,
		show_services || show_appmgr || show_settings ||
		show_launcher || show_home);

	if (show_services) {
		return;
	}
	if (show_appmgr) {
		return;
	}
	if (show_settings) {
		kx_ui_settings_update(ui);
		return;
	}
	if (!show_launcher) {
		return;
	}

	int first = ui->page * KX_UI_PAGE_SIZE;
	uint64_t signature = games_mode
		? games_signature(ui, games, first)
		: launcher_signature(ui, apps, first);
	bool signature_valid = games_mode
		? ui->games_signature_valid
		: ui->launcher_signature_valid;
	uint64_t previous = games_mode
		? ui->games_signature
		: ui->launcher_signature;
	bool rebuild = !signature_valid || signature != previous;
	if (rebuild) {
		if (ui->group != NULL) {
			for (int i = 0; i < ui->card_count; i++) {
				if (ui->cards[i] != NULL) {
					lv_group_remove_obj(ui->cards[i]);
				}
			}
		}
		lv_obj_clean(ui->launcher_grid);
		for (int i = 0; i < KX_UI_PAGE_SIZE; i++) {
			ui->cards[i] = NULL;
		}
		ui->card_count = 0;

		int margin = ui->hd ? 24 : 16;
		int gap = ui->hd ? 14 : 10;
		int head = ui->hd ? 40 : 28;
		int footer = ui->hd ? 28 : 22;
		int card_width = (ui->width - margin * 2 - gap * 2) / 3;
		int card_height = (ui->content_height - margin * 2 - head - 8 -
			footer - gap * 2) / 3;
		if (card_height < (ui->hd ? 120 : 76)) {
			card_height = ui->hd ? 120 : 76;
		}
		if (ui->hd) {
			if (card_width > 360) card_width = 360;
			if (card_height > 156) card_height = 156;
		}

		for (int slot = 0; slot < KX_UI_PAGE_SIZE; slot++) {
			int index = first + slot;
			if (games_mode) {
				if (index >= games->count) break;
				struct kx_game *game = &games->games[index];
				char subtitle[64];
				snprintf(subtitle, sizeof(subtitle), "%s · %s",
					game->system,
					game->core_available ? "可启动" : "核心未安装");
				build_card(ui, slot, game->title, subtitle, true,
					card_width, card_height);
			} else {
				if (index >= apps->count) break;
				struct kx_app *app = &apps->apps[index];
				build_card(ui, slot, app->name, app->comment, false,
					card_width, card_height);
			}
		}

		if (games_mode) {
			ui->games_signature = signature;
			ui->games_signature_valid = true;
		} else {
			ui->launcher_signature = signature;
			ui->launcher_signature_valid = true;
		}
	}

	if (ui->card_count == 0) {
		if (rebuild) {
			lv_obj_t *empty = label(ui->launcher_grid,
				games_mode ? "游戏目录为空\n"
					"将 ROM 放入 /roms 或 ~/roms"
				: "应用列表为空",
				ui->font_body, COLOR_MUTED);
			lv_obj_set_width(empty, LV_PCT(100));
			lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
		}
	} else {
		if (ui->focus >= ui->card_count) ui->focus = ui->card_count - 1;
		if (ui->focus < 0) ui->focus = 0;
		if (ui->group != NULL) {
			lv_group_focus_obj(ui->cards[ui->focus]);
		}
	}
	lv_label_set_text_fmt(ui->launcher_hint, "%d / %d", ui->page + 1, pages);
}

static void launch_external_app(const struct kx_app *app) {
	char command[1200];
	snprintf(command, sizeof(command),
		"if command -v keynux-launch >/dev/null 2>&1; then "
		"KEYNUX_PROFILE=%s keynux-launch %s; else %s; fi",
		app->profile, app->exec, app->exec);
	kx_spawn(command);
}

void kx_ui_overlay_launch(struct kx_ui *ui) {
	int index = ui->page * KX_UI_PAGE_SIZE + ui->focus;
	if (ui->launcher_mode == KX_LAUNCHER_GAMES) {
		struct kx_game_list *list = kx_games_get();
		if (index < 0 || index >= list->count) {
			return;
		}
		struct kx_game *game = &list->games[index];
		if (!game->core_available) {
			kx_ui_toast(ui->server, "核心未安装，游戏暂不能启动");
			kx_ui_update_all(ui->server);
			return;
		}
		ui->launcher_open = false;
		if (!kx_game_launch(game)) {
			kx_ui_toast(ui->server, "RetroArch 未能启动");
			kx_ui_update_all(ui->server);
			return;
		}
		kx_ui_update_all(ui->server);
		return;
	}

	struct kx_app_list *list = kx_apps_get();
	if (index < 0 || index >= list->count) {
		return;
	}
	if (strcmp(list->apps[index].exec, KX_UI_SETTINGS_EXEC) == 0) {
		kx_ui_settings_show(ui->server, true);
		return;
	}
	if (strcmp(list->apps[index].exec, KX_UI_APPMGR_EXEC) == 0) {
		kx_ui_appmgr_show(ui->server, true, false);
		return;
	}
	ui->launcher_open = false;
	launch_external_app(&list->apps[index]);
	kx_ui_update_all(ui->server);
}

bool kx_ui_overlay_key(struct kx_ui *ui, enum kx_btn button, bool pressed) {
	if (!ui->launcher_open || !pressed) {
		return ui->launcher_open;
	}
	bool games_mode = ui->launcher_mode == KX_LAUNCHER_GAMES;
	int total = games_mode ? kx_games_get()->count : kx_apps_get()->count;
	int pages = (total + KX_UI_PAGE_SIZE - 1) / KX_UI_PAGE_SIZE;
	if (pages < 1) pages = 1;

	switch (button) {
	case KX_BTN_X:
		ui->launcher_mode = games_mode ? KX_LAUNCHER_APPS
			: KX_LAUNCHER_GAMES;
		ui->page = 0;
		ui->focus = 0;
		ui->launcher_signature_valid = false;
		ui->games_signature_valid = false;
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_LEFT:
		if (ui->focus > 0) ui->focus--;
		else if (ui->page > 0) { ui->page--; ui->focus = KX_UI_PAGE_SIZE - 1; }
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_RIGHT:
		if (ui->focus + 1 < ui->card_count) ui->focus++;
		else if (ui->page + 1 < pages) { ui->page++; ui->focus = 0; }
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_UP:
		if (ui->focus >= 3) ui->focus -= 3;
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_DOWN:
		if (ui->focus + 3 < ui->card_count) ui->focus += 3;
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_L1:
		if (ui->page > 0) ui->page--;
		ui->focus = 0;
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_R1:
		if (ui->page + 1 < pages) ui->page++;
		ui->focus = 0;
		kx_ui_update_all(ui->server);
		break;
	case KX_BTN_A:
		kx_ui_overlay_launch(ui);
		break;
	case KX_BTN_B:
	case KX_BTN_Y:
		ui->launcher_open = false;
		kx_ui_update_all(ui->server);
		break;
	default:
		break;
	}
	return true;
}
