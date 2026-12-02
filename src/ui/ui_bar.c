#include "ui_internal.h"

#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/view.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define COLOR_BAR_BG 0x0d1420
#define COLOR_BAR_LINE 0x26344a
#define COLOR_TEXT 0xf2f6fc
#define COLOR_MUTED 0x91a0b8
#define COLOR_ACCENT 0x5b9cff
#define COLOR_OK 0x6ee7b7
#define COLOR_DANGER 0xff6b6b

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t len) {
	const unsigned char *bytes = data;
	for (size_t i = 0; i < len; i++) {
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

static uint64_t bar_signature(struct kx_ui *ui) {
	uint64_t hash = 1469598103934665603ull;
	int count = ui->output->view_count;
	int active = ui->output->active != NULL
		? kx_output_view_index(ui->output, ui->output->active) : -1;
	hash = hash_bytes(hash, &count, sizeof(count));
	hash = hash_bytes(hash, &active, sizeof(active));
	struct kx_view *view;
	wl_list_for_each(view, &ui->output->views, output_link) {
		const char *title = kx_view_title(view);
		hash = hash_bytes(hash, title, strlen(title));
		const unsigned char separator = 0;
		hash = hash_bytes(hash, &separator, 1);
	}
	return hash;
}

static void style_tab(lv_obj_t *tab, bool active, int height) {
	lv_obj_set_height(tab, height);
	lv_obj_set_style_radius(tab, 5, 0);
	lv_obj_set_style_bg_opa(tab, active ? LV_OPA_COVER : LV_OPA_TRANSP,
		0);
	lv_obj_set_style_bg_color(tab, lv_color_hex(COLOR_ACCENT), 0);
	lv_obj_set_style_border_width(tab, 0, 0);
	lv_obj_set_style_outline_width(tab, 0, 0);
	lv_obj_set_style_pad_hor(tab, 7, 0);
	lv_obj_set_style_pad_ver(tab, 0, 0);
	lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
}

static void fit_tab_text(char *buf, size_t cap, int index,
		const char *title, int max_width, int font_px) {
	snprintf(buf, cap, "%d  %s", index + 1, title);
	if (max_width <= font_px) {
		buf[0] = '\0';
		return;
	}

	char clipped[128];
	int budget = max_width - font_px;
	int used = 0;
	size_t pos = 0;
	while (buf[pos] != '\0') {
		unsigned char c = (unsigned char)buf[pos];
		size_t step = 1;
		if ((c & 0xe0) == 0xc0) {
			step = 2;
		} else if ((c & 0xf0) == 0xe0) {
			step = 3;
		} else if ((c & 0xf8) == 0xf0) {
			step = 4;
		}
		int advance = step == 1 ? (font_px * 11 + 9) / 20 : font_px;
		if (used + advance > budget) {
			break;
		}
		used += advance;
		pos += step;
	}
	if (buf[pos] == '\0') {
		return;
	}
	snprintf(clipped, sizeof(clipped), "%.*s…", (int)pos, buf);
	snprintf(buf, cap, "%s", clipped);
}

void kx_ui_bar_build(struct kx_ui *ui) {
	ui->bar_root = lv_obj_create(NULL);
	lv_obj_remove_style_all(ui->bar_root);
	lv_obj_set_size(ui->bar_root, ui->width, KX_UI_BAR_HEIGHT);
	lv_obj_set_style_bg_color(ui->bar_root, lv_color_hex(COLOR_BAR_BG), 0);
	lv_obj_set_style_bg_opa(ui->bar_root, LV_OPA_COVER, 0);
	lv_obj_set_style_border_side(ui->bar_root, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_width(ui->bar_root, 1, 0);
	lv_obj_set_style_border_color(ui->bar_root, lv_color_hex(COLOR_BAR_LINE),
		0);
	lv_obj_set_flex_flow(ui->bar_root, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(ui->bar_root, LV_FLEX_ALIGN_START,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_hor(ui->bar_root, 8, 0);
	lv_obj_set_style_pad_column(ui->bar_root, 8, 0);

	lv_obj_t *brand = lv_label_create(ui->bar_root);
	lv_label_set_text(brand, "KEYNUX");
	lv_obj_set_style_text_font(brand, ui->font_small, 0);
	lv_obj_set_style_text_color(brand, lv_color_hex(COLOR_ACCENT), 0);
	lv_obj_set_style_text_letter_space(brand, 2, 0);

	lv_obj_t *divider = lv_obj_create(ui->bar_root);
	lv_obj_remove_style_all(divider);
	lv_obj_set_size(divider, 1, ui->hd ? 14 : 12);
	lv_obj_set_style_bg_color(divider, lv_color_hex(COLOR_BAR_LINE), 0);
	lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);

	ui->tabs = lv_obj_create(ui->bar_root);
	lv_obj_remove_style_all(ui->tabs);
	lv_obj_set_height(ui->tabs, ui->hd ? 26 : 24);
	lv_obj_set_flex_grow(ui->tabs, 1);
	lv_obj_set_flex_flow(ui->tabs, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(ui->tabs, LV_FLEX_ALIGN_START,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(ui->tabs, 4, 0);
	lv_obj_remove_flag(ui->tabs, LV_OBJ_FLAG_SCROLLABLE);

	ui->status = lv_label_create(ui->bar_root);
	lv_label_set_text(ui->status, "");
	lv_obj_set_style_text_font(ui->status, ui->font_small, 0);
	lv_obj_set_style_text_color(ui->status, lv_color_hex(COLOR_MUTED), 0);

	ui->sys = lv_label_create(ui->bar_root);
	lv_label_set_text(ui->sys, "");
	lv_obj_set_style_text_font(ui->sys, ui->font_small, 0);
	lv_obj_set_style_text_color(ui->sys, lv_color_hex(COLOR_ACCENT), 0);

	ui->battery = lv_label_create(ui->bar_root);
	lv_label_set_text(ui->battery, "");
	lv_obj_set_style_text_font(ui->battery, ui->font_small, 0);
	lv_obj_set_style_text_color(ui->battery, lv_color_hex(COLOR_TEXT), 0);
	lv_obj_add_flag(ui->battery, LV_OBJ_FLAG_HIDDEN);

	ui->clock = lv_label_create(ui->bar_root);
	lv_label_set_text(ui->clock, "--:--");
	lv_obj_set_style_text_font(ui->clock, ui->font_small, 0);
	lv_obj_set_style_text_color(ui->clock, lv_color_hex(COLOR_TEXT), 0);

}

void kx_ui_bar_update(struct kx_ui *ui) {
	if (ui->bar_root == NULL) {
		return;
	}
	uint64_t signature = bar_signature(ui);
	if (ui->bar_signature_valid && signature == ui->bar_signature) {
		kx_ui_bar_clock(ui);
		kx_ui_bar_system(ui);
		return;
	}
	ui->bar_signature = signature;
	ui->bar_signature_valid = true;
	lv_obj_clean(ui->tabs);

	int count = ui->output->view_count;
	int index = 0;
	int active = ui->output->active != NULL
		? kx_output_view_index(ui->output, ui->output->active) : -1;

	int available = ui->width - 150 - (count > 0 ? 4 * (count - 1) : 0);
	struct kx_power_status power;
	kx_power_get_status(ui->server->power, &power);
	if (power.battery_present) {
		available -= ui->hd ? 58 : 44;
	}
	if (available < 80) {
		available = 80;
	}
	int tab_width = count > 0 ? available / count : 0;
	int tab_width_max = ui->hd ? 220 : 148;
	if (tab_width > tab_width_max) tab_width = tab_width_max;
	if (tab_width < 52) tab_width = 52;

	struct kx_view *view;
	wl_list_for_each(view, &ui->output->views, output_link) {
		bool is_active = index == active;
		lv_obj_t *tab = lv_obj_create(ui->tabs);
		lv_obj_remove_style_all(tab);
		lv_obj_set_size(tab, tab_width, 20);
		style_tab(tab, is_active, ui->hd ? 26 : 20);

		lv_obj_t *label = lv_label_create(tab);
		lv_obj_set_style_text_font(label, ui->font_small, 0);
		lv_obj_set_style_text_color(label, lv_color_hex(is_active
			? 0x08111e : COLOR_MUTED), 0);
		char text[128];
		fit_tab_text(text, sizeof(text), index, kx_view_title(view),
			tab_width - 16, ui->hd ? KX_UI_FONT_SMALL_HD : KX_UI_FONT_SMALL);
		lv_label_set_text(label, text);
		lv_obj_set_size(label, tab_width - 16, ui->hd ? 26 : 20);
		lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
		lv_obj_center(label);
		index++;
	}

	if (count == 0) {
		lv_obj_t *hint = lv_label_create(ui->tabs);
		lv_label_set_text(hint, "桌面");
		lv_obj_set_style_text_font(hint, ui->font_small, 0);
		lv_obj_set_style_text_color(hint, lv_color_hex(COLOR_MUTED), 0);
	}

	kx_ui_bar_system(ui);

	char clock_text[16];
	time_t now = time(NULL);
	struct tm *local = localtime(&now);
	if (local != NULL) {
		strftime(clock_text, sizeof(clock_text), "%H:%M", local);
		lv_label_set_text(ui->clock, clock_text);
	}
}

void kx_ui_bar_clock(struct kx_ui *ui) {
	if (ui == NULL || ui->clock == NULL) {
		return;
	}
	char text[16];
	time_t now = time(NULL);
	struct tm *local = localtime(&now);
	if (local == NULL) {
		return;
	}
	strftime(text, sizeof(text), "%H:%M", local);
	const char *current = lv_label_get_text(ui->clock);
	if (current == NULL || strcmp(current, text) != 0) {
		lv_label_set_text(ui->clock, text);
	}
}


static bool net_has_wireless(void) {
	DIR *dir = opendir("/sys/class/net");
	if (dir == NULL) {
		return false;
	}
	bool found = false;
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL) {
		if (entry->d_name[0] == '.') {
			continue;
		}
		char path[300];
		snprintf(path, sizeof(path), "/sys/class/net/%s/wireless",
			entry->d_name);
		if (access(path, F_OK) == 0) {
			found = true;
			break;
		}
	}
	closedir(dir);
	return found;
}

static void update_battery(struct kx_ui *ui) {
	struct kx_power_status power;
	kx_power_get_status(ui->server->power, &power);
	if (!power.battery_present) {
		if (ui->battery_text[0] != '\0') {
			ui->battery_text[0] = '\0';
			lv_label_set_text(ui->battery, "");
		}
		lv_obj_add_flag(ui->battery, LV_OBJ_FLAG_HIDDEN);
		return;
	}

	char text[16];
	if (power.capacity < 0) {
		snprintf(text, sizeof(text), "--%%");
	} else {
		snprintf(text, sizeof(text), "%d%%%s", power.capacity,
			power.battery_state == KX_POWER_BATTERY_CHARGING ||
				(power.battery_state == KX_POWER_BATTERY_FULL &&
					power.ac_online) ? "+" : "");
	}
	if (strcmp(text, ui->battery_text) != 0) {
		snprintf(ui->battery_text, sizeof(ui->battery_text), "%s", text);
		lv_label_set_text(ui->battery, text);
	}
	uint32_t color = COLOR_TEXT;
	if (power.battery_state == KX_POWER_BATTERY_CHARGING ||
			(power.battery_state == KX_POWER_BATTERY_FULL &&
				power.ac_online)) {
		color = COLOR_OK;
	} else if (power.capacity >= 0 && power.capacity <= 10) {
		color = COLOR_DANGER;
	}
	lv_obj_set_style_text_color(ui->battery, lv_color_hex(color), 0);
	lv_obj_remove_flag(ui->battery, LV_OBJ_FLAG_HIDDEN);
}

void kx_ui_bar_system(struct kx_ui *ui) {
	if (ui == NULL || ui->sys == NULL) {
		return;
	}
	uint64_t now = (uint64_t)time(NULL) * 1000;
	if (ui->sys_last_ms != 0 && now - ui->sys_last_ms < 2000) {
		return;
	}
	ui->sys_last_ms = now;
	update_battery(ui);

	char text[32] = "";
	if (net_has_wireless()) {
		snprintf(text, sizeof(text), "WLAN");
	}
	if (access("/sys/class/bluetooth/hci0", F_OK) == 0) {
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
			"%sBT", text[0] != '\0' ? "  " : "");
	}
	if (strcmp(text, ui->sys_text) != 0) {
		snprintf(ui->sys_text, sizeof(ui->sys_text), "%s", text);
		lv_label_set_text(ui->sys, text);
	}
}
