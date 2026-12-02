/* 电源菜单：集中提供休眠、重启与关机，并显示当前电池状态。 */
#include "ui_internal.h"

#include "keynux/output.h"
#include "keynux/power.h"

#include <stdio.h>
#include <string.h>

#define COLOR_BG 0x0a101b
#define COLOR_PANEL 0x121c2c
#define COLOR_PANEL_2 0x172338
#define COLOR_LINE 0x26344a
#define COLOR_TEXT 0xf2f6fc
#define COLOR_MUTED 0x91a0b8
#define COLOR_ACCENT 0x5b9cff
#define COLOR_DANGER 0xff6b6b

static const char *const row_names[KX_UI_POWER_ROWS] = {
	"休眠",
	"重启",
	"关机",
};

static const char *const row_hints[KX_UI_POWER_ROWS] = {
	"进入低功耗，按电源键唤醒",
	"结束所有应用并重启系统",
	"结束所有应用并关闭系统",
};

static lv_obj_t *label(lv_obj_t *parent, const char *text, lv_font_t *font,
		uint32_t color) {
	lv_obj_t *item = lv_label_create(parent);
	lv_label_set_text(item, text);
	lv_obj_set_style_text_font(item, font, 0);
	lv_obj_set_style_text_color(item, lv_color_hex(color), 0);
	return item;
}

static const char *battery_state_text(enum kx_power_battery_state state) {
	switch (state) {
	case KX_POWER_BATTERY_CHARGING:
		return "充电中";
	case KX_POWER_BATTERY_DISCHARGING:
		return "放电中";
	case KX_POWER_BATTERY_FULL:
		return "已充满";
	case KX_POWER_BATTERY_IDLE:
		return "未充电";
	default:
		return "状态未知";
	}
}

static void format_detail(struct kx_ui *ui, char *out, size_t size) {
	struct kx_power_status status;
	kx_power_get_status(ui->server->power, &status);
	if (!status.battery_present) {
		snprintf(out, size, "未检测到电池，电源动作使用系统默认策略");
		return;
	}
	if (status.capacity < 0) {
		snprintf(out, size, "电池%s", battery_state_text(status.battery_state));
		return;
	}
	char time[32] = "";
	if (status.seconds_left >= 0) {
		int minutes = (status.seconds_left + 59) / 60;
		snprintf(time, sizeof(time), " · 约 %d 小时 %d 分",
			minutes / 60, minutes % 60);
	}
	snprintf(out, size, "电池 %d%% · %s%s%s", status.capacity,
		battery_state_text(status.battery_state), time,
		status.ac_online && status.battery_state != KX_POWER_BATTERY_CHARGING
			? " · 已接电源" : "");
}

static void activate(struct kx_ui *ui, int id) {
	if (id < 0 || id >= KX_UI_POWER_ROWS) {
		return;
	}
	if (id == 0) {
		kx_ui_power_show(ui->server, false);
		kx_power_action(ui->server, KX_POWER_SUSPEND);
		return;
	}
	if (ui->power_confirm != id) {
		ui->power_confirm = id;
		kx_ui_power_update(ui);
		return;
	}
	kx_ui_power_show(ui->server, false);
	kx_power_action(ui->server,
		id == 1 ? KX_POWER_REBOOT : KX_POWER_OFF);
}

static void row_clicked(lv_event_t *event) {
	struct kx_ui *ui = lv_event_get_user_data(event);
	lv_obj_t *row = lv_event_get_target(event);
	int id = (int)(intptr_t)lv_obj_get_user_data(row);
	ui->power_focus = id;
	if (ui->power_group != NULL) {
		lv_group_focus_obj(row);
	}
	activate(ui, id);
}

static void build_row(struct kx_ui *ui, int id) {
	lv_obj_t *row = lv_obj_create(ui->power_list);
	lv_obj_remove_style_all(row);
	lv_obj_set_width(row, LV_PCT(100));
	lv_obj_set_height(row, ui->hd ? 64 : 46);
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

	lv_obj_t *text = lv_obj_create(row);
	lv_obj_remove_style_all(text);
	lv_obj_set_height(text, LV_PCT(100));
	lv_obj_set_flex_grow(text, 1);
	lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(text, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(text, LV_OBJ_FLAG_SCROLLABLE);
	label(text, row_names[id], ui->font_body, COLOR_TEXT);
	label(text, row_hints[id], ui->font_small, COLOR_MUTED);

	lv_obj_t *value = label(row, "", ui->font_small,
		id == 0 ? COLOR_ACCENT : COLOR_MUTED);
	lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);

	ui->power_rows[id] = row;
	ui->power_values[id] = value;
	if (ui->power_group != NULL) {
		lv_group_add_obj(ui->power_group, row);
	}
}

void kx_ui_power_build(struct kx_ui *ui) {
	ui->power = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(ui->power);
	lv_obj_set_size(ui->power, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(ui->power, lv_color_hex(COLOR_BG), 0);
	lv_obj_set_style_bg_grad_color(ui->power, lv_color_hex(0x101d33), 0);
	lv_obj_set_style_bg_grad_dir(ui->power, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(ui->power, LV_OPA_COVER, 0);
	lv_obj_set_flex_flow(ui->power, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(ui->power, ui->hd ? 24 : 16, 0);
	lv_obj_set_style_pad_row(ui->power, ui->hd ? 12 : 8, 0);
	lv_obj_remove_flag(ui->power, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *head = lv_obj_create(ui->power);
	lv_obj_remove_style_all(head);
	lv_obj_set_width(head, LV_PCT(100));
	lv_obj_set_height(head, ui->hd ? 40 : 28);
	lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_border_width(head, 1, 0);
	lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(head, lv_color_hex(COLOR_LINE), 0);
	label(head, "电源", ui->font_title, COLOR_TEXT);
	ui->power_detail = label(head, "", ui->font_small, COLOR_MUTED);
	lv_obj_set_style_text_align(ui->power_detail, LV_TEXT_ALIGN_RIGHT, 0);

	ui->power_list = lv_obj_create(ui->power);
	lv_obj_remove_style_all(ui->power_list);
	lv_obj_set_width(ui->power_list, LV_PCT(100));
	lv_obj_set_flex_grow(ui->power_list, 1);
	lv_obj_set_flex_flow(ui->power_list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(ui->power_list, LV_FLEX_ALIGN_START,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(ui->power_list, ui->hd ? 8 : 6, 0);
	lv_obj_remove_flag(ui->power_list, LV_OBJ_FLAG_SCROLLABLE);

	for (int id = 0; id < KX_UI_POWER_ROWS; id++) {
		build_row(ui, id);
	}

	lv_obj_t *footer = label(ui->power,
		"↑ / ↓ 选择    A 确认    B 返回", ui->font_small, COLOR_MUTED);
	lv_obj_set_style_pad_top(footer, 2, 0);
	lv_obj_add_flag(ui->power, LV_OBJ_FLAG_HIDDEN);
}

void kx_ui_power_update(struct kx_ui *ui) {
	if (ui->power == NULL || !ui->power_open) {
		return;
	}
	if (ui->power_focus < 0) {
		ui->power_focus = 0;
	}
	if (ui->power_focus >= KX_UI_POWER_ROWS) {
		ui->power_focus = KX_UI_POWER_ROWS - 1;
	}
	char detail[128];
	format_detail(ui, detail, sizeof(detail));
	lv_label_set_text(ui->power_detail, detail);

	for (int id = 0; id < KX_UI_POWER_ROWS; id++) {
		const char *value = id == 0 ? "立即" : "按 A 选择";
		if (ui->power_confirm == id) {
			value = "再按 A 确认";
		}
		lv_label_set_text(ui->power_values[id], value);
		lv_obj_set_style_text_color(ui->power_values[id],
			lv_color_hex(ui->power_confirm == id ? COLOR_DANGER
				: (id == 0 ? COLOR_ACCENT : COLOR_MUTED)), 0);
		lv_obj_set_style_border_color(ui->power_rows[id],
			lv_color_hex(ui->power_confirm == id ? COLOR_DANGER
				: COLOR_LINE), 0);
	}
	if (ui->power_group != NULL) {
		lv_group_focus_obj(ui->power_rows[ui->power_focus]);
	}
}

bool kx_ui_power_key(struct kx_ui *ui, enum kx_btn button, bool pressed) {
	if (!ui->power_open) {
		return false;
	}
	if (!pressed) {
		return true;
	}
	switch (button) {
	case KX_BTN_UP:
		ui->power_focus--;
		if (ui->power_focus < 0) {
			ui->power_focus = KX_UI_POWER_ROWS - 1;
		}
		ui->power_confirm = -1;
		kx_ui_power_update(ui);
		break;
	case KX_BTN_DOWN:
		ui->power_focus++;
		if (ui->power_focus >= KX_UI_POWER_ROWS) {
			ui->power_focus = 0;
		}
		ui->power_confirm = -1;
		kx_ui_power_update(ui);
		break;
	case KX_BTN_A:
		activate(ui, ui->power_focus);
		break;
	case KX_BTN_B:
	case KX_BTN_Y:
		kx_ui_power_show(ui->server, false);
		break;
	default:
		break;
	}
	return true;
}

void kx_ui_power_show(struct kx_server *server, bool open) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode || open == ui->power_open) {
		return;
	}
	if (open) {
		ui->power_open = true;
		ui->launcher_open = false;
		ui->settings_open = false;
		ui->home_visible = false;
		ui->pointer_down = false;
		ui->power_focus = 0;
		ui->power_confirm = -1;
		if (ui->pointer != NULL && ui->power_group != NULL) {
			lv_indev_set_group(ui->pointer, ui->power_group);
		}
	} else {
		ui->power_open = false;
		ui->power_confirm = -1;
		if (ui->pointer != NULL && ui->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->group);
		}
	}
	kx_ui_update_all(server);
}

void kx_ui_power_toggle(struct kx_server *server) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	kx_ui_power_show(server, !output->ui->power_open);
}

void kx_ui_get_power_state(struct kx_server *server,
		struct kx_ui_power_state *state) {
	if (state == NULL) {
		return;
	}
	state->open = false;
	state->focus = 0;
	state->count = KX_UI_POWER_ROWS;
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL || output->ui->game_mode) {
		return;
	}
	state->open = output->ui->power_open;
	state->focus = output->ui->power_focus;
}
