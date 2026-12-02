/* 应用管理界面：LVGL 行、焦点、确认框与提示。 */
#include "ui_internal.h"

#include "appmgr_client.h"
#include "keynux/focus.h"
#include "keynux/output.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>


struct kx_appmgr {
	struct kx_ui *ui;
	lv_obj_t *root;
	lv_obj_t *list;
	lv_obj_t *title;
	lv_obj_t *hint;
	lv_obj_t *status;
	lv_obj_t *footer;
	lv_obj_t *rows[KX_APPMGR_ROWS];
	lv_obj_t *names[KX_APPMGR_ROWS];
	lv_obj_t *subs[KX_APPMGR_ROWS];
	lv_obj_t *actions[KX_APPMGR_ROWS];
	lv_obj_t *confirm;
	lv_obj_t *confirm_title;
	lv_obj_t *confirm_body;
	lv_group_t *group;
	struct kx_appmgr_list catalog;
	int shown[KX_APPMGR_MAX_APPS];
	int shown_count;
	int page;
	int focus;
	bool confirm_open;
	bool confirm_remove;
	bool confirm_upgrade;
	bool installed_only;
	bool busy;
	uint64_t busy_since;
	uint64_t last_poll;
	char message[160];
	char last_state[16];
};

static void load_apps(struct kx_appmgr *mgr) {
	kx_appmgr_list_load(&mgr->catalog);
}

static const struct kx_app_entry *focused_entry(struct kx_appmgr *mgr) {
	int slot = mgr->page * KX_APPMGR_ROWS + mgr->focus;
	if (mgr->focus < 0 || slot < 0 || slot >= mgr->shown_count) {
		return NULL;
	}
	int index = mgr->shown[slot];
	if (index < 0 || index >= mgr->catalog.count) {
		return NULL;
	}
	return &mgr->catalog.entries[index];
}

static void close_confirm(struct kx_appmgr *mgr) {
	mgr->confirm_open = false;
	mgr->confirm_remove = false;
	mgr->confirm_upgrade = false;
	if (mgr->confirm != NULL) {
		lv_obj_add_flag(mgr->confirm, LV_OBJ_FLAG_HIDDEN);
	}
}

static int installed_count(struct kx_appmgr *mgr) {
	int count = 0;
	for (int i = 0; i < mgr->catalog.count; i++) {
		if (mgr->catalog.entries[i].installed) {
			count++;
		}
	}
	return count;
}

static void open_upgrade_confirm(struct kx_appmgr *mgr) {
	int count = installed_count(mgr);
	if (count == 0) {
		kx_ui_toast(mgr->ui->server, "尚未安装可选功能");
		return;
	}
	if (mgr->busy) {
		kx_ui_toast(mgr->ui->server, "软件包任务仍在进行");
		return;
	}
	mgr->confirm_open = true;
	mgr->confirm_remove = false;
	mgr->confirm_upgrade = true;
	lv_label_set_text(mgr->confirm_title, "更新可选功能？");
	lv_label_set_text_fmt(mgr->confirm_body,
		"将把 %d 个已安装的应用更新到软件仓库的最新版本。\n"
		"Keynux 核心系统仍由系统更新单独维护。", count);
	lv_obj_remove_flag(mgr->confirm, LV_OBJ_FLAG_HIDDEN);
}

static void open_confirm(struct kx_appmgr *mgr) {
	const struct kx_app_entry *entry = focused_entry(mgr);
	if (entry == NULL) {
		return;
	}
	if (mgr->busy) {
		kx_ui_toast(mgr->ui->server, "软件包任务仍在进行");
		return;
	}
	mgr->confirm_open = true;
	mgr->confirm_remove = entry->installed;
	mgr->confirm_upgrade = false;
	char title[160];
	snprintf(title, sizeof(title), "%s %s？",
		entry->installed ? "卸载" : "安装", entry->name);
	lv_label_set_text(mgr->confirm_title, title);
	lv_label_set_text(mgr->confirm_body, entry->installed
		? "将移除该软件包及其不再需要的依赖。"
		: "需要联网下载，安装期间请保持供电。");
	lv_obj_remove_flag(mgr->confirm, LV_OBJ_FLAG_HIDDEN);
}

static void begin_action(struct kx_appmgr *mgr) {
	if (mgr->confirm_upgrade) {
		if (!kx_appmgr_upgrade()) {
			return;
		}
		mgr->busy = true;
		mgr->busy_since = kx_ui_now_ms();
		snprintf(mgr->message, sizeof(mgr->message), "正在更新可选功能");
		snprintf(mgr->last_state, sizeof(mgr->last_state), "running");
		close_confirm(mgr);
		kx_ui_appmgr_update(mgr->ui);
		return;
	}
	const struct kx_app_entry *entry = focused_entry(mgr);
	if (entry == NULL || !kx_appmgr_submit(entry, mgr->confirm_remove)) {
		return;
	}
	mgr->busy = true;
	mgr->busy_since = kx_ui_now_ms();
	snprintf(mgr->message, sizeof(mgr->message), "%s %s",
		mgr->confirm_remove ? "正在卸载" : "正在安装", entry->name);
	snprintf(mgr->last_state, sizeof(mgr->last_state), "running");
	close_confirm(mgr);
	kx_ui_appmgr_update(mgr->ui);
}

static void row_clicked(lv_event_t *event) {
	struct kx_appmgr *mgr = lv_event_get_user_data(event);
	lv_obj_t *row = lv_event_get_target(event);
	int slot = (int)(intptr_t)lv_obj_get_user_data(row);
	if (mgr == NULL || slot < 0 || slot >= mgr->shown_count) {
		return;
	}
	mgr->focus = slot;
	if (mgr->group != NULL) {
		lv_group_focus_obj(row);
	}
	open_confirm(mgr);
}

static void build_row(struct kx_appmgr *mgr, int slot) {
	struct kx_ui *ui = mgr->ui;
	lv_obj_t *row = lv_obj_create(mgr->list);
	lv_obj_remove_style_all(row);
	lv_obj_set_width(row, LV_PCT(100));
	lv_obj_set_height(row, ui->hd ? 76 : 56);
	lv_obj_set_style_bg_color(row, lv_color_hex(KX_COLOR_PANEL), 0);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(row, 1, 0);
	lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(row, lv_color_hex(KX_COLOR_LINE), 0);
	lv_obj_set_style_border_color(row, lv_color_hex(KX_COLOR_ACCENT),
		LV_STATE_FOCUSED);
	lv_obj_set_style_border_width(row, 2, LV_STATE_FOCUSED);
	lv_obj_set_style_border_side(row, LV_BORDER_SIDE_FULL,
		LV_STATE_FOCUSED);
	lv_obj_set_style_bg_color(row, lv_color_hex(KX_COLOR_PANEL_2),
		LV_STATE_FOCUSED);
	lv_obj_set_style_radius(row, ui->hd ? 10 : 8, 0);
	lv_obj_set_style_pad_hor(row, ui->hd ? 16 : 10, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_user_data(row, (void *)(intptr_t)slot);
	lv_obj_add_event_cb(row, row_clicked, LV_EVENT_CLICKED, mgr);

	lv_obj_t *names = lv_obj_create(row);
	lv_obj_remove_style_all(names);
	lv_obj_set_width(names, LV_PCT(42));
	lv_obj_set_height(names, LV_PCT(100));
	lv_obj_set_flex_flow(names, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(names, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_remove_flag(names, LV_OBJ_FLAG_SCROLLABLE);
	mgr->names[slot] = kx_ui_label(names, "", ui->font_body, KX_COLOR_TEXT);
	lv_label_set_long_mode(mgr->names[slot], LV_LABEL_LONG_DOT);
	lv_obj_set_width(mgr->names[slot], LV_PCT(100));
	mgr->subs[slot] = kx_ui_label(names, "", ui->font_small, KX_COLOR_MUTED);
	lv_label_set_long_mode(mgr->subs[slot], LV_LABEL_LONG_DOT);
	lv_obj_set_width(mgr->subs[slot], LV_PCT(100));

	mgr->actions[slot] = kx_ui_label(row, "", ui->font_small, KX_COLOR_ACCENT);
	lv_obj_set_style_text_align(mgr->actions[slot], LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_width(mgr->actions[slot], LV_PCT(18));

	mgr->rows[slot] = row;
	if (mgr->group != NULL) {
		lv_group_add_obj(mgr->group, row);
	}
}

void kx_ui_appmgr_build(struct kx_ui *ui) {
	struct kx_appmgr *mgr = calloc(1, sizeof(*mgr));
	if (mgr == NULL) {
		return;
	}
	mgr->ui = ui;
	mgr->focus = 0;
	mgr->page = 0;
	snprintf(mgr->message, sizeof(mgr->message), "软件包服务就绪");
	mgr->group = lv_group_create();
	lv_group_set_wrap(mgr->group, false);

	mgr->root = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(mgr->root);
	lv_obj_set_size(mgr->root, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(mgr->root, lv_color_hex(KX_COLOR_BG), 0);
	lv_obj_set_style_bg_grad_color(mgr->root, lv_color_hex(0x101d33), 0);
	lv_obj_set_style_bg_grad_dir(mgr->root, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(mgr->root, LV_OPA_COVER, 0);
	lv_obj_set_flex_flow(mgr->root, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(mgr->root, ui->hd ? 24 : 16, 0);
	lv_obj_set_style_pad_row(mgr->root, ui->hd ? 10 : 6, 0);
	lv_obj_remove_flag(mgr->root, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *head = lv_obj_create(mgr->root);
	lv_obj_remove_style_all(head);
	lv_obj_set_width(head, LV_PCT(100));
	lv_obj_set_height(head, ui->hd ? 40 : 28);
	lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_border_width(head, 1, 0);
	lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_color(head, lv_color_hex(KX_COLOR_LINE), 0);
	mgr->title = kx_ui_label(head, "应用管理", ui->font_title, KX_COLOR_TEXT);
	mgr->hint = kx_ui_label(head, "", ui->font_small, KX_COLOR_MUTED);

	mgr->status = kx_ui_label(mgr->root, "", ui->font_small, KX_COLOR_MUTED);
	lv_label_set_long_mode(mgr->status, LV_LABEL_LONG_DOT);
	lv_obj_set_width(mgr->status, LV_PCT(100));

	mgr->list = lv_obj_create(mgr->root);
	lv_obj_remove_style_all(mgr->list);
	lv_obj_set_width(mgr->list, LV_PCT(100));
	lv_obj_set_flex_grow(mgr->list, 1);
	lv_obj_set_flex_flow(mgr->list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(mgr->list, LV_FLEX_ALIGN_START,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(mgr->list, ui->hd ? 8 : 5, 0);
	lv_obj_remove_flag(mgr->list, LV_OBJ_FLAG_SCROLLABLE);

	for (int slot = 0; slot < KX_APPMGR_ROWS; slot++) {
		build_row(mgr, slot);
	}

	mgr->footer = kx_ui_label(mgr->root,
		"A 安装/卸载  START 更新  X 刷新  Y 筛选  B 返回", ui->font_small,
		KX_COLOR_MUTED);
	lv_obj_set_style_pad_top(mgr->footer, 2, 0);

	mgr->confirm = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(mgr->confirm);
	lv_obj_set_size(mgr->confirm, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(mgr->confirm, lv_color_hex(0x000000), 0);
	lv_obj_set_style_bg_opa(mgr->confirm, LV_OPA_70, 0);
	lv_obj_set_flex_flow(mgr->confirm, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(mgr->confirm, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(mgr->confirm, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(mgr->confirm, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(mgr->confirm, LV_OBJ_FLAG_HIDDEN);

	lv_obj_t *panel = lv_obj_create(mgr->confirm);
	lv_obj_remove_style_all(panel);
	lv_obj_set_width(panel, LV_PCT(ui->hd ? 62 : 78));
	lv_obj_set_height(panel, ui->hd ? 176 : 138);
	lv_obj_set_style_bg_color(panel, lv_color_hex(KX_COLOR_PANEL_2), 0);
	lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(panel, 12, 0);
	lv_obj_set_style_border_width(panel, 1, 0);
	lv_obj_set_style_border_color(panel, lv_color_hex(KX_COLOR_LINE), 0);
	lv_obj_set_style_pad_all(panel, ui->hd ? 20 : 14, 0);
	lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(panel, 8, 0);
	mgr->confirm_title = kx_ui_label(panel, "", ui->font_body, KX_COLOR_TEXT);
	lv_label_set_long_mode(mgr->confirm_title, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(mgr->confirm_title, LV_PCT(100));
	lv_obj_set_style_text_align(mgr->confirm_title, LV_TEXT_ALIGN_CENTER, 0);
	mgr->confirm_body = kx_ui_label(panel, "", ui->font_small, KX_COLOR_MUTED);
	lv_label_set_long_mode(mgr->confirm_body, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(mgr->confirm_body, LV_PCT(100));
	lv_obj_set_style_text_align(mgr->confirm_body, LV_TEXT_ALIGN_CENTER, 0);
	kx_ui_label(panel, "A 确认    B 取消", ui->font_small, KX_COLOR_ACCENT);

	lv_obj_add_flag(mgr->root, LV_OBJ_FLAG_HIDDEN);
	ui->appmgr = mgr;
	if (ui->appmgr_open) {
		load_apps(mgr);
	}
}

void kx_ui_appmgr_destroy(struct kx_ui *ui) {
	if (ui->appmgr == NULL) {
		return;
	}
	if (ui->pointer != NULL) {
		lv_indev_set_group(ui->pointer, NULL);
	}
	if (ui->appmgr->group != NULL) {
		lv_group_delete(ui->appmgr->group);
		ui->appmgr->group = NULL;
	}
	free(ui->appmgr);
	ui->appmgr = NULL;
	ui->appmgr_open = false;
}

void kx_ui_appmgr_visible(struct kx_ui *ui, bool visible) {
	if (ui->appmgr == NULL || ui->appmgr->root == NULL) {
		return;
	}
	if (visible) {
		lv_obj_remove_flag(ui->appmgr->root, LV_OBJ_FLAG_HIDDEN);
		if (ui->pointer != NULL && ui->appmgr->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->appmgr->group);
		}
	} else {
		lv_obj_add_flag(ui->appmgr->root, LV_OBJ_FLAG_HIDDEN);
	}
}

void kx_ui_appmgr_hide(struct kx_ui *ui) {
	if (ui->appmgr == NULL) {
		return;
	}
	if (ui->appmgr->root != NULL) {
		lv_obj_add_flag(ui->appmgr->root, LV_OBJ_FLAG_HIDDEN);
	}
	close_confirm(ui->appmgr);
}

void kx_ui_appmgr_update(struct kx_ui *ui) {
	struct kx_appmgr *mgr = ui->appmgr;
	if (mgr == NULL || mgr->root == NULL) {
		return;
	}
	mgr->shown_count = 0;
	for (int i = 0; i < mgr->catalog.count; i++) {
		if (mgr->installed_only && !mgr->catalog.entries[i].installed) {
			continue;
		}
		mgr->shown[mgr->shown_count++] = i;
	}
	int pages = (mgr->shown_count + KX_APPMGR_ROWS - 1) / KX_APPMGR_ROWS;
	if (pages < 1) pages = 1;
	if (mgr->page >= pages) mgr->page = pages - 1;
	if (mgr->page < 0) mgr->page = 0;
	int page_start = mgr->page * KX_APPMGR_ROWS;
	int page_count = mgr->shown_count - page_start;
	if (page_count > KX_APPMGR_ROWS) page_count = KX_APPMGR_ROWS;
	if (page_count < 0) page_count = 0;
	if (mgr->focus >= page_count) {
		mgr->focus = page_count > 0 ? page_count - 1 : 0;
	}
	if (mgr->focus < 0) mgr->focus = 0;

	for (int slot = 0; slot < KX_APPMGR_ROWS; slot++) {
		int index = mgr->page * KX_APPMGR_ROWS + slot;
		if (index >= mgr->shown_count) {
			lv_obj_add_flag(mgr->rows[slot], LV_OBJ_FLAG_HIDDEN);
			continue;
		}
		lv_obj_remove_flag(mgr->rows[slot], LV_OBJ_FLAG_HIDDEN);
		const struct kx_app_entry *entry =
			&mgr->catalog.entries[mgr->shown[index]];
		lv_label_set_text(mgr->names[slot], entry->name);
		char subtitle[192];
		if (entry->installed && entry->version[0] != '\0') {
			snprintf(subtitle, sizeof(subtitle), "%s · %s %s",
				entry->category, entry->package, entry->version);
		} else {
			snprintf(subtitle, sizeof(subtitle), "%s · %s",
				entry->category, entry->package);
		}
		lv_label_set_text(mgr->subs[slot], subtitle);
		lv_label_set_text(mgr->actions[slot],
			entry->installed ? "卸载" : "安装");
		lv_obj_set_style_text_color(mgr->actions[slot],
			lv_color_hex(entry->installed ? KX_COLOR_OK : KX_COLOR_ACCENT), 0);
	}
	if (page_count > 0 && mgr->group != NULL) {
		lv_group_focus_obj(mgr->rows[mgr->focus]);
	}

	lv_label_set_text_fmt(mgr->hint, "%d 个应用 · 第 %d/%d 页",
		mgr->shown_count, mgr->page + 1, pages);
	lv_label_set_text(mgr->status,
		mgr->catalog.error[0] != '\0' ? mgr->catalog.error : mgr->message);
	lv_obj_set_style_text_color(mgr->status,
		lv_color_hex(mgr->catalog.error[0] != '\0' ? KX_COLOR_WARN : KX_COLOR_MUTED), 0);
	lv_label_set_text_fmt(mgr->footer,
		"A 安装/卸载  START 更新  X 刷新  Y %s  B 返回",
		mgr->installed_only ? "全部" : "已安装");
	if (mgr->confirm_open) {
		lv_obj_remove_flag(mgr->confirm, LV_OBJ_FLAG_HIDDEN);
	}
}

void kx_ui_appmgr_reload(struct kx_server *server) {
	struct kx_ui *ui = server->focused_output != NULL
		? server->focused_output->ui : NULL;
	if (ui == NULL || ui->appmgr == NULL) {
		return;
	}
	load_apps(ui->appmgr);
	kx_ui_appmgr_update(ui);
}

void kx_ui_appmgr_poll(struct kx_ui *ui) {
	struct kx_appmgr *mgr = ui->appmgr;
	if (mgr == NULL || !ui->appmgr_open) {
		return;
	}
	uint64_t now = kx_ui_now_ms();
	if (now - mgr->last_poll < 500) {
		return;
	}
	mgr->last_poll = now;
	struct kx_pkg_status status;
	kx_appmgr_read_status(&status);
	if (status.state[0] == '\0') {
		if (mgr->busy && now - mgr->busy_since > 5000) {
			mgr->busy = false;
			snprintf(mgr->message, sizeof(mgr->message),
				"软件包服务未响应，请检查 keynux-pkgd");
			kx_ui_toast(ui->server, "软件包服务未响应");
		} else {
			kx_ui_appmgr_update(ui);
			return;
		}
	} else if (strcmp(status.state, "running") == 0) {
		mgr->busy = true;
		mgr->busy_since = now;
		if (status.message[0] != '\0') {
			snprintf(mgr->message, sizeof(mgr->message), "%s",
				status.message);
		}
		snprintf(mgr->last_state, sizeof(mgr->last_state), "running");
	} else if (strcmp(mgr->last_state, "running") == 0) {
		mgr->busy = false;
		mgr->last_state[0] = '\0';
		if (status.message[0] != '\0') {
			snprintf(mgr->message, sizeof(mgr->message), "%s",
				status.message);
			kx_ui_toast(ui->server, status.message);
		}
		load_apps(mgr);
		kx_apps_reload();
	}
	kx_ui_appmgr_update(ui);
}

bool kx_ui_appmgr_key(struct kx_ui *ui, enum kx_btn button, bool pressed) {
	struct kx_appmgr *mgr = ui->appmgr;
	if (mgr == NULL || !ui->appmgr_open) {
		return false;
	}
	if (!pressed) {
		return true;
	}
	if (mgr->confirm_open) {
		if (button == KX_BTN_A) {
			begin_action(mgr);
		} else if (button == KX_BTN_B) {
			close_confirm(mgr);
		}
		return true;
	}
	if (mgr->busy && (button == KX_BTN_A || button == KX_BTN_X ||
			button == KX_BTN_Y || button == KX_BTN_START)) {
		kx_ui_toast(ui->server, "软件包任务仍在进行");
		return true;
	}
	int pages = (mgr->shown_count + KX_APPMGR_ROWS - 1) / KX_APPMGR_ROWS;
	if (pages < 1) pages = 1;
	int page_start = mgr->page * KX_APPMGR_ROWS;
	int page_count = mgr->shown_count - page_start;
	if (page_count > KX_APPMGR_ROWS) page_count = KX_APPMGR_ROWS;
	if (page_count < 0) page_count = 0;
	switch (button) {
	case KX_BTN_UP:
		if (mgr->focus > 0) {
			mgr->focus--;
		} else if (mgr->page > 0) {
			mgr->page--;
			int previous = mgr->shown_count - mgr->page * KX_APPMGR_ROWS;
			mgr->focus = previous < KX_APPMGR_ROWS ? previous - 1 : KX_APPMGR_ROWS - 1;
			if (mgr->focus < 0) mgr->focus = 0;
		}
		break;
	case KX_BTN_DOWN:
		if (mgr->focus + 1 < page_count) {
			mgr->focus++;
		} else if (mgr->page + 1 < pages) {
			mgr->page++;
			mgr->focus = 0;
		}
		break;
	case KX_BTN_LEFT:
		if (mgr->focus > 0) mgr->focus--;
		break;
	case KX_BTN_RIGHT:
		if (mgr->focus + 1 < page_count) mgr->focus++;
		break;
	case KX_BTN_L1:
		if (mgr->page > 0) {
			mgr->page--;
			mgr->focus = 0;
		}
		break;
	case KX_BTN_R1:
		if (mgr->page + 1 < pages) {
			mgr->page++;
			mgr->focus = 0;
		}
		break;
	case KX_BTN_A:
		open_confirm(mgr);
		break;
	case KX_BTN_X:
		mgr->catalog.error[0] = '\0';
		if (!kx_appmgr_refresh()) {
			break;
		}
		mgr->busy = true;
		mgr->busy_since = kx_ui_now_ms();
		snprintf(mgr->message, sizeof(mgr->message), "正在刷新软件仓库");
		snprintf(mgr->last_state, sizeof(mgr->last_state), "running");
		break;
	case KX_BTN_START:
		open_upgrade_confirm(mgr);
		break;
	case KX_BTN_Y:
		mgr->installed_only = !mgr->installed_only;
		mgr->page = 0;
		mgr->focus = 0;
		break;
	case KX_BTN_B:
		kx_ui_appmgr_show(ui->server, false, ui->appmgr_return_settings);
		return true;
	default:
		break;
	}
	kx_ui_appmgr_update(ui);
	return true;
}

void kx_ui_appmgr_show(struct kx_server *server, bool open,
		bool from_settings) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode && open) {
		return;
	}
	if (open == ui->appmgr_open) {
		return;
	}
	if (open) {
		ui->appmgr_open = true;
		ui->appmgr_return_settings = from_settings;
		ui->launcher_open = false;
		ui->settings_open = false;
		ui->power_open = false;
		ui->home_visible = false;
		ui->pointer_down = false;
		if (ui->appmgr != NULL) {
			ui->appmgr->confirm_open = false;
			ui->appmgr->confirm_upgrade = false;
			ui->appmgr->page = 0;
			ui->appmgr->focus = 0;
			ui->appmgr->catalog.error[0] = '\0';
			load_apps(ui->appmgr);
			if (ui->pointer != NULL && ui->appmgr->group != NULL) {
				lv_indev_set_group(ui->pointer, ui->appmgr->group);
			}
		}
	} else {
		ui->appmgr_open = false;
		if (ui->appmgr != NULL) {
			close_confirm(ui->appmgr);
		}
		if (from_settings) {
			ui->settings_open = true;
			if (ui->pointer != NULL && ui->settings_group != NULL) {
				lv_indev_set_group(ui->pointer, ui->settings_group);
			}
		} else {
			ui->launcher_open = true;
			if (ui->pointer != NULL && ui->group != NULL) {
				lv_indev_set_group(ui->pointer, ui->group);
			}
		}
	}
	kx_ui_update_all(server);
}

bool kx_ui_appmgr_action(struct kx_server *server, const char *package,
		bool remove) {
	struct kx_app_entry entry = {0};
	snprintf(entry.package, sizeof(entry.package), "%s",
		package != NULL ? package : "");
	struct kx_appmgr_list catalog;
	if (kx_appmgr_list_load(&catalog)) {
		for (int i = 0; i < catalog.count; i++) {
			if (strcmp(catalog.entries[i].package, entry.package) == 0) {
				entry = catalog.entries[i];
				break;
			}
		}
	}
	if (!kx_appmgr_submit(&entry, remove)) {
		return false;
	}
	struct kx_ui *ui = server->focused_output != NULL
		? server->focused_output->ui : NULL;
	if (ui != NULL && ui->appmgr != NULL) {
		ui->appmgr->busy = true;
		ui->appmgr->busy_since = kx_ui_now_ms();
		snprintf(ui->appmgr->message, sizeof(ui->appmgr->message),
			"%s %s", remove ? "正在卸载" : "正在安装", package);
		snprintf(ui->appmgr->last_state,
			sizeof(ui->appmgr->last_state), "running");
		kx_ui_appmgr_update(ui);
	}
	return true;
}

void kx_ui_get_appmgr_state(struct kx_server *server,
		struct kx_ui_appmgr_state *state) {
	if (state == NULL) {
		return;
	}
	memset(state, 0, sizeof(*state));
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL || output->ui->game_mode) {
		return;
	}
	struct kx_ui *ui = output->ui;
	state->open = ui->appmgr_open;
	if (ui->appmgr == NULL) {
		return;
	}
	state->focus = ui->appmgr->focus;
	state->count = ui->appmgr->shown_count;
	state->page = ui->appmgr->page;
	int pages = (ui->appmgr->shown_count + KX_APPMGR_ROWS - 1) / KX_APPMGR_ROWS;
	state->pages = pages > 0 ? pages : 1;
	state->busy = ui->appmgr->busy;
	state->installed_only = ui->appmgr->installed_only;
	snprintf(state->state, sizeof(state->state), "%s",
		ui->appmgr->last_state);
	snprintf(state->message, sizeof(state->message), "%s",
		ui->appmgr->message);
}
