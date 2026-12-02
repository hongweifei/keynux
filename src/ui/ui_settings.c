/* 设置中心：在同一个覆盖层里调整桌面布局、缩放与指针参数。 */
#include "ui_internal.h"

#include "keynux/config.h"
#include "keynux/layout.h"
#include "keynux/output.h"
#include "keynux/view.h"

#include <stdio.h>
#include <string.h>

#define COLOR_BG 0x0a101b
#define COLOR_PANEL 0x121c2c
#define COLOR_PANEL_2 0x172338
#define COLOR_LINE 0x26344a
#define COLOR_TEXT 0xf2f6fc
#define COLOR_MUTED 0x91a0b8
#define COLOR_ACCENT 0x5b9cff

static const char *const row_names[KX_UI_SETTINGS_ROWS] = {
	"窗口布局",
	"缩放模式",
	"指针死区",
	"指针加速曲线",
	"指针最大速度",
	"交换 X/Y 键",
	"长按确认",
	"应用管理",
	"网络服务",
};

static lv_obj_t *label(lv_obj_t *parent, const char *text, lv_font_t *font,
		uint32_t color) {
	lv_obj_t *item = lv_label_create(parent);
	lv_label_set_text(item, text);
	lv_obj_set_style_text_font(item, font, 0);
	lv_obj_set_style_text_color(item, lv_color_hex(color), 0);
	return item;
}

static void format_value(struct kx_ui *ui, int id, char *out, size_t size) {
	struct kx_config *config = &ui->server->config;
	switch (id) {
	case 0:
		snprintf(out, size, "%s",
			config->layout_mode == KX_LAYOUT_KIOSK ? "独占" : "标签");
		break;
	case 1:
		switch (config->scale_mode) {
		case KX_SCALE_FIT:
			snprintf(out, size, "适应");
			break;
		case KX_SCALE_STRETCH:
			snprintf(out, size, "拉伸");
			break;
		default:
			snprintf(out, size, "原生");
			break;
		}
		break;
	case 2:
		snprintf(out, size, "%.2f", config->pointer_deadzone);
		break;
	case 3:
		snprintf(out, size, "%.1f", config->pointer_curve);
		break;
	case 4:
		snprintf(out, size, "%.0f px/s", config->pointer_max_speed);
		break;
	case 5:
		snprintf(out, size, "%s", config->swap_xy ? "开启" : "关闭");
		break;
	case 6:
		snprintf(out, size, "%.1f s", config->pointer_tap_hold_ms / 1000.0);
		break;
	default:
		snprintf(out, size, "打开");
		break;
	}
}

static bool store_settings(struct kx_ui *ui) {
	char path[512];
	if (!kx_config_user_path(path, sizeof(path))) {
		return false;
	}
	return kx_config_save(&ui->server->config, path);
}

static void adjust_setting(struct kx_ui *ui, int id, int direction) {
	struct kx_config *config = &ui->server->config;
	struct kx_server *server = ui->server;
	switch (id) {
	case 0:
		config->layout_mode = config->layout_mode == KX_LAYOUT_KIOSK
			? KX_LAYOUT_TABBED : KX_LAYOUT_KIOSK;
		kx_layout_set_mode(server, config->layout_mode);
		break;
	case 1: {
		int mode = (int)config->scale_mode + (direction >= 0 ? 1 : -1);
		mode = (mode % 3 + 3) % 3;
		config->scale_mode = (enum kx_scale_mode)mode;
		struct kx_view *view;
		wl_list_for_each(view, &server->views, link) {
			kx_view_set_scale_mode(view, config->scale_mode);
		}
		break;
	}
	case 2:
		config->pointer_deadzone += direction * 0.02;
		if (config->pointer_deadzone < 0.02) {
			config->pointer_deadzone = 0.02;
		}
		if (config->pointer_deadzone > 0.40) {
			config->pointer_deadzone = 0.40;
		}
		break;
	case 3:
		config->pointer_curve += direction * 0.1;
		if (config->pointer_curve < 0.8) {
			config->pointer_curve = 0.8;
		}
		if (config->pointer_curve > 3.0) {
			config->pointer_curve = 3.0;
		}
		break;
	case 4:
		config->pointer_max_speed += direction * 100.0;
		if (config->pointer_max_speed < 300.0) {
			config->pointer_max_speed = 300.0;
		}
		if (config->pointer_max_speed > 1800.0) {
			config->pointer_max_speed = 1800.0;
		}
		break;
	case 5:
		config->swap_xy = !config->swap_xy;
		break;
	case 6:
		config->pointer_tap_hold_ms += direction * 250;
		if (config->pointer_tap_hold_ms < 1000) {
			config->pointer_tap_hold_ms = 1000;
		}
		if (config->pointer_tap_hold_ms > 5000) {
			config->pointer_tap_hold_ms = 5000;
		}
		break;
	case 7:
		if (direction >= 0) {
			kx_ui_appmgr_show(server, true, true);
		}
		return;
	case 8:
		if (direction >= 0) {
			kx_ui_services_show(server, true, true);
		}
		return;
	default:
		return;
	}

	bool saved = store_settings(ui);
	kx_ui_update_all(server);
	kx_ui_toast(server, saved ? "设置已保存" : "设置已生效，保存未完成");
}

static void row_clicked(lv_event_t *event) {
	struct kx_ui *ui = lv_event_get_user_data(event);
	lv_obj_t *row = lv_event_get_target(event);
	int id = (int)(intptr_t)lv_obj_get_user_data(row);
	if (id < 0 || id >= KX_UI_SETTINGS_ROWS) {
		return;
	}
	ui->settings_focus = id;
	if (ui->settings_group != NULL) {
		lv_group_focus_obj(row);
	}
	adjust_setting(ui, id, 1);
}

static void build_row(struct kx_ui *ui, int id) {
	lv_obj_t *row = lv_obj_create(ui->settings_list);
	lv_obj_remove_style_all(row);
	lv_obj_set_width(row, LV_PCT(100));
	lv_obj_set_height(row, ui->hd ? 52 : 34);
	lv_obj_set_style_bg_color(row, lv_color_hex(COLOR_PANEL), 0);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(row, 1, 0);
	lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(row, lv_color_hex(COLOR_LINE), 0);
	lv_obj_set_style_border_color(row, lv_color_hex(COLOR_ACCENT),
		LV_STATE_FOCUSED);
	lv_obj_set_style_border_width(row, 2, LV_STATE_FOCUSED);
	lv_obj_set_style_border_side(row, LV_BORDER_SIDE_FULL,
		LV_STATE_FOCUSED);
	lv_obj_set_style_bg_color(row, lv_color_hex(COLOR_PANEL_2),
		LV_STATE_FOCUSED);
	lv_obj_set_style_radius(row, ui->hd ? 10 : 8, 0);
	lv_obj_set_style_pad_hor(row, ui->hd ? 18 : 12, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_user_data(row, (void *)(intptr_t)id);
	lv_obj_add_event_cb(row, row_clicked, LV_EVENT_CLICKED, ui);

	label(row, row_names[id], ui->font_body, COLOR_TEXT);
	lv_obj_t *value = label(row, "", ui->font_body, COLOR_ACCENT);
	lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);

	ui->settings_rows[id] = row;
	ui->settings_values[id] = value;
	if (ui->settings_group != NULL) {
		lv_group_add_obj(ui->settings_group, row);
	}
}

void kx_ui_settings_build(struct kx_ui *ui) {
	ui->settings = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(ui->settings);
	lv_obj_set_size(ui->settings, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(ui->settings, lv_color_hex(COLOR_BG), 0);
	lv_obj_set_style_bg_grad_color(ui->settings, lv_color_hex(0x101d33), 0);
	lv_obj_set_style_bg_grad_dir(ui->settings, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(ui->settings, LV_OPA_COVER, 0);
	lv_obj_set_flex_flow(ui->settings, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(ui->settings, ui->hd ? 24 : 16, 0);
	lv_obj_set_style_pad_row(ui->settings, ui->hd ? 12 : 8, 0);
	lv_obj_remove_flag(ui->settings, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *head = lv_obj_create(ui->settings);
	lv_obj_remove_style_all(head);
	lv_obj_set_width(head, LV_PCT(100));
	lv_obj_set_height(head, ui->hd ? 40 : 28);
	lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_border_width(head, 1, 0);
	lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(head, lv_color_hex(COLOR_LINE), 0);
	label(head, "设置", ui->font_title, COLOR_TEXT);
	label(head, "更改自动保存至用户配置", ui->font_small, COLOR_MUTED);

	ui->settings_list = lv_obj_create(ui->settings);
	lv_obj_remove_style_all(ui->settings_list);
	lv_obj_set_width(ui->settings_list, LV_PCT(100));
	lv_obj_set_flex_grow(ui->settings_list, 1);
	lv_obj_set_flex_flow(ui->settings_list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(ui->settings_list, LV_FLEX_ALIGN_START,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(ui->settings_list, ui->hd ? 8 : 4, 0);
	lv_obj_remove_flag(ui->settings_list, LV_OBJ_FLAG_SCROLLABLE);

	for (int id = 0; id < KX_UI_SETTINGS_ROWS; id++) {
		build_row(ui, id);
	}

	lv_obj_t *footer = label(ui->settings,
		"← / → 调整    A 切换    B 返回启动器",
		ui->font_small, COLOR_MUTED);
	lv_obj_set_style_pad_top(footer, 2, 0);
	lv_obj_add_flag(ui->settings, LV_OBJ_FLAG_HIDDEN);
}

void kx_ui_settings_update(struct kx_ui *ui) {
	if (ui->settings == NULL || !ui->settings_open) {
		return;
	}
	if (ui->settings_focus < 0) {
		ui->settings_focus = 0;
	}
	if (ui->settings_focus >= KX_UI_SETTINGS_ROWS) {
		ui->settings_focus = KX_UI_SETTINGS_ROWS - 1;
	}
	for (int id = 0; id < KX_UI_SETTINGS_ROWS; id++) {
		char text[32];
		format_value(ui, id, text, sizeof(text));
		lv_label_set_text(ui->settings_values[id], text);
	}
	if (ui->settings_group != NULL) {
		lv_group_focus_obj(ui->settings_rows[ui->settings_focus]);
	}
}

bool kx_ui_settings_key(struct kx_ui *ui, enum kx_btn button, bool pressed) {
	if (!ui->settings_open) {
		return false;
	}
	if (!pressed) {
		return true;
	}
	switch (button) {
	case KX_BTN_UP:
		ui->settings_focus--;
		if (ui->settings_focus < 0) {
			ui->settings_focus = KX_UI_SETTINGS_ROWS - 1;
		}
		kx_ui_settings_update(ui);
		break;
	case KX_BTN_DOWN:
		ui->settings_focus++;
		if (ui->settings_focus >= KX_UI_SETTINGS_ROWS) {
			ui->settings_focus = 0;
		}
		kx_ui_settings_update(ui);
		break;
	case KX_BTN_LEFT:
		adjust_setting(ui, ui->settings_focus, -1);
		break;
	case KX_BTN_RIGHT:
	case KX_BTN_A:
		adjust_setting(ui, ui->settings_focus, 1);
		break;
	case KX_BTN_B:
	case KX_BTN_Y:
		kx_ui_settings_show(ui->server, false);
		break;
	default:
		break;
	}
	return true;
}

void kx_ui_settings_show(struct kx_server *server, bool open) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode) {
		return;
	}
	if (open == ui->settings_open) {
		return;
	}
	if (open) {
		ui->settings_open = true;
		ui->launcher_open = false;
		ui->power_open = false;
		ui->home_visible = false;
		ui->pointer_down = false;
		ui->settings_focus = 0;
		if (ui->pointer != NULL && ui->settings_group != NULL) {
			lv_indev_set_group(ui->pointer, ui->settings_group);
		}
		if (ui->settings_group != NULL && ui->settings_rows[0] != NULL) {
			lv_group_focus_obj(ui->settings_rows[0]);
		}
	} else {
		ui->settings_open = false;
		ui->launcher_open = true;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	kx_ui_update_all(server);
}

void kx_ui_get_settings_state(struct kx_server *server,
		struct kx_ui_settings_state *state) {
	if (state == NULL) {
		return;
	}
	state->open = false;
	state->focus = 0;
	state->count = KX_UI_SETTINGS_ROWS;
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL || output->ui->game_mode) {
		return;
	}
	state->open = output->ui->settings_open;
	state->focus = output->ui->settings_focus;
}
