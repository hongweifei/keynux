/* 网络服务：读取登记表并启停 systemd 单元。 */
#include "ui_internal.h"

#include "keynux/focus.h"
#include "keynux/output.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLOR_BG 0x0a101b
#define COLOR_PANEL 0x121c2c
#define COLOR_PANEL_2 0x172338
#define COLOR_LINE 0x26344a
#define COLOR_TEXT 0xf2f6fc
#define COLOR_MUTED 0x91a0b8
#define COLOR_ACCENT 0x5b9cff
#define COLOR_OK 0x6ee7b7
#define COLOR_WARN 0xffb86b

struct kx_service_entry {
	char id[16];
	char name[32];
	char unit[48];
	char package[48];
	int port;
	char description[64];
	bool installed;
	bool active;
	bool enabled;
};

struct kx_service_mgr {
	struct kx_ui *ui;
	lv_obj_t *root;
	lv_obj_t *title;
	lv_obj_t *hint;
	lv_obj_t *status;
	lv_obj_t *list;
	lv_obj_t *footer;
	lv_obj_t *rows[KX_UI_SERVICE_ROWS];
	lv_obj_t *names[KX_UI_SERVICE_ROWS];
	lv_obj_t *subs[KX_UI_SERVICE_ROWS];
	lv_obj_t *actions[KX_UI_SERVICE_ROWS];
	lv_group_t *group;
	struct kx_service_entry entries[KX_UI_MAX_SERVICES];
	int count;
	int shown_count;
	int focus;
	int page;
	uint64_t last_poll;
	uint64_t busy_since;
	bool busy;
	enum kx_service_action pending_action;
	char pending_id[16];
	char message[160];
	char error[96];
};

static bool safe_id(const char *id) {
	if (id == NULL || id[0] == '\0') {
		return false;
	}
	for (const char *cursor = id; *cursor != '\0'; cursor++) {
		if ((*cursor >= 'a' && *cursor <= 'z') ||
				(*cursor >= '0' && *cursor <= '9') ||
				*cursor == '-') {
			continue;
		}
		return false;
	}
	return true;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, lv_font_t *font,
		uint32_t color) {
	lv_obj_t *item = lv_label_create(parent);
	lv_label_set_text(item, text);
	lv_obj_set_style_text_font(item, font, 0);
	lv_obj_set_style_text_color(item, lv_color_hex(color), 0);
	return item;
}

static char *next_field(char **cursor) {
	if (cursor == NULL || *cursor == NULL) {
		return NULL;
	}
	char *field = *cursor;
	char *tab = strchr(field, '\t');
	if (tab != NULL) {
		*tab = '\0';
		*cursor = tab + 1;
	} else {
		*cursor = NULL;
	}
	return field;
}

static bool read_services(struct kx_service_mgr *mgr) {
	const char *program = getenv("KEYNUX_SERVICE");
	if (program == NULL || program[0] == '\0') {
		program = "keynux-service";
	}
	char command[256];
	snprintf(command, sizeof(command), "%s --plain list 2>/dev/null",
		program);
	FILE *pipe = popen(command, "r");
	if (pipe == NULL) {
		snprintf(mgr->error, sizeof(mgr->error), "无法启动服务管理命令");
		return false;
	}

	struct kx_service_entry loaded[KX_UI_MAX_SERVICES];
	int count = 0;
	char line[768];
	while (count < KX_UI_MAX_SERVICES && fgets(line, sizeof(line), pipe)) {
		char *cursor = line;
		char *id = next_field(&cursor);
		char *name = next_field(&cursor);
		char *port = next_field(&cursor);
		char *unit = next_field(&cursor);
		char *installed = next_field(&cursor);
		char *active = next_field(&cursor);
		char *enabled = next_field(&cursor);
		char *description = next_field(&cursor);
		if (id == NULL || name == NULL || port == NULL || unit == NULL ||
				installed == NULL || active == NULL ||
				enabled == NULL || description == NULL ||
				!safe_id(id)) {
			continue;
		}
		description[strcspn(description, "\r\n")] = '\0';
		struct kx_service_entry *entry = &loaded[count];
		memset(entry, 0, sizeof(*entry));
		snprintf(entry->id, sizeof(entry->id), "%s", id);
		snprintf(entry->name, sizeof(entry->name), "%s", name);
		snprintf(entry->unit, sizeof(entry->unit), "%s", unit);
		entry->port = atoi(port);
		snprintf(entry->description, sizeof(entry->description), "%s",
			description);
		entry->installed = atoi(installed) != 0;
		entry->active = atoi(active) != 0;
		entry->enabled = atoi(enabled) != 0;
		count++;
	}
	int status = pclose(pipe);
	if (count == 0) {
		snprintf(mgr->error, sizeof(mgr->error),
			status == 0 ? "服务登记表为空" : "服务管理命令不可用");
		return false;
	}
	memcpy(mgr->entries, loaded, sizeof(loaded[0]) * (size_t)count);
	mgr->count = count;
	mgr->error[0] = '\0';
	return true;
}

static struct kx_service_entry *focused_entry(struct kx_service_mgr *mgr) {
	int index = mgr->page * KX_UI_SERVICE_ROWS + mgr->focus;
	if (index < 0 || index >= mgr->count) {
		return NULL;
	}
	return &mgr->entries[index];
}

static struct kx_service_entry *find_entry(struct kx_service_mgr *mgr,
		const char *id) {
	for (int i = 0; i < mgr->count; i++) {
		if (strcmp(mgr->entries[i].id, id) == 0) {
			return &mgr->entries[i];
		}
	}
	return NULL;
}

static const char *action_name(enum kx_service_action action) {
	switch (action) {
	case KX_SERVICE_START: return "start";
	case KX_SERVICE_STOP: return "stop";
	case KX_SERVICE_ENABLE: return "enable";
	case KX_SERVICE_DISABLE: return "disable";
	default: return "";
	}
}

static const char *action_verb(enum kx_service_action action) {
	switch (action) {
	case KX_SERVICE_START: return "正在启动";
	case KX_SERVICE_STOP: return "正在停止";
	case KX_SERVICE_ENABLE: return "正在设置开机启用";
	case KX_SERVICE_DISABLE: return "正在设置开机禁用";
	default: return "";
	}
}

static bool target_reached(const struct kx_service_entry *entry,
		enum kx_service_action action) {
	switch (action) {
	case KX_SERVICE_START: return entry->active;
	case KX_SERVICE_STOP: return !entry->active;
	case KX_SERVICE_ENABLE: return entry->enabled;
	case KX_SERVICE_DISABLE: return !entry->enabled;
	default: return true;
	}
}

static void toggle_active(struct kx_service_mgr *mgr) {
	struct kx_service_entry *entry = focused_entry(mgr);
	if (entry == NULL) {
		return;
	}
	if (!entry->installed) {
		kx_ui_toast(mgr->ui->server, "服务未安装，请先安装对应软件包");
		return;
	}
	kx_ui_services_action(mgr->ui->server, entry->id,
		entry->active ? KX_SERVICE_STOP : KX_SERVICE_START);
}

static void toggle_enabled(struct kx_service_mgr *mgr) {
	struct kx_service_entry *entry = focused_entry(mgr);
	if (entry == NULL) {
		return;
	}
	if (!entry->installed) {
		kx_ui_toast(mgr->ui->server, "服务未安装，请先安装对应软件包");
		return;
	}
	kx_ui_services_action(mgr->ui->server, entry->id,
		entry->enabled ? KX_SERVICE_DISABLE : KX_SERVICE_ENABLE);
}

static void row_clicked(lv_event_t *event) {
	struct kx_service_mgr *mgr = lv_event_get_user_data(event);
	lv_obj_t *row = lv_event_get_target(event);
	int slot = (int)(intptr_t)lv_obj_get_user_data(row);
	if (mgr == NULL || slot < 0 || slot >= mgr->shown_count) {
		return;
	}
	if (mgr->busy) {
		kx_ui_toast(mgr->ui->server, "服务操作仍在进行");
		return;
	}
	mgr->focus = slot;
	if (mgr->group != NULL) {
		lv_group_focus_obj(row);
	}
	toggle_active(mgr);
}

static void build_row(struct kx_service_mgr *mgr, int slot) {
	struct kx_ui *ui = mgr->ui;
	lv_obj_t *row = lv_obj_create(mgr->list);
	lv_obj_remove_style_all(row);
	lv_obj_set_width(row, LV_PCT(100));
	lv_obj_set_height(row, ui->hd ? 76 : 56);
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
	lv_obj_set_width(names, LV_PCT(46));
	lv_obj_set_height(names, LV_PCT(100));
	lv_obj_set_flex_flow(names, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(names, LV_FLEX_ALIGN_CENTER,
		LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_remove_flag(names, LV_OBJ_FLAG_SCROLLABLE);
	mgr->names[slot] = label(names, "", ui->font_body, COLOR_TEXT);
	lv_label_set_long_mode(mgr->names[slot], LV_LABEL_LONG_DOT);
	lv_obj_set_width(mgr->names[slot], LV_PCT(100));
	mgr->subs[slot] = label(names, "", ui->font_small, COLOR_MUTED);
	lv_label_set_long_mode(mgr->subs[slot], LV_LABEL_LONG_DOT);
	lv_obj_set_width(mgr->subs[slot], LV_PCT(100));

	mgr->actions[slot] = label(row, "", ui->font_small, COLOR_MUTED);
	lv_obj_set_style_text_align(mgr->actions[slot], LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_width(mgr->actions[slot], LV_PCT(30));

	mgr->rows[slot] = row;
	if (mgr->group != NULL) {
		lv_group_add_obj(mgr->group, row);
	}
}

void kx_ui_services_build(struct kx_ui *ui) {
	struct kx_service_mgr *mgr = calloc(1, sizeof(*mgr));
	if (mgr == NULL) {
		return;
	}
	mgr->ui = ui;
	snprintf(mgr->message, sizeof(mgr->message), "按 A 启动或停止");
	mgr->group = lv_group_create();
	lv_group_set_wrap(mgr->group, false);
	ui->services_group = mgr->group;

	mgr->root = lv_obj_create(ui->overlay_root);
	lv_obj_remove_style_all(mgr->root);
	lv_obj_set_size(mgr->root, ui->width, ui->content_height);
	lv_obj_set_style_bg_color(mgr->root, lv_color_hex(COLOR_BG), 0);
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
	lv_obj_set_style_border_color(head, lv_color_hex(COLOR_LINE), 0);
	mgr->title = label(head, "网络服务", ui->font_title, COLOR_TEXT);
	mgr->hint = label(head, "", ui->font_small, COLOR_MUTED);

	mgr->status = label(mgr->root, "", ui->font_small, COLOR_MUTED);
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

	for (int slot = 0; slot < KX_UI_SERVICE_ROWS; slot++) {
		build_row(mgr, slot);
	}

	mgr->footer = label(mgr->root,
		"A 启动/停止  Y 开机自启  X 刷新  B 返回", ui->font_small,
		COLOR_MUTED);
	lv_obj_set_style_pad_top(mgr->footer, 2, 0);

	lv_obj_add_flag(mgr->root, LV_OBJ_FLAG_HIDDEN);
	ui->services = mgr;
	if (ui->services_open) {
		read_services(mgr);
	}
}

void kx_ui_services_destroy(struct kx_ui *ui) {
	if (ui->services == NULL) {
		return;
	}
	if (ui->services->group != NULL) {
		lv_group_delete(ui->services->group);
	}
	ui->services_group = NULL;
	free(ui->services);
	ui->services = NULL;
	ui->services_open = false;
}

void kx_ui_services_visible(struct kx_ui *ui, bool visible) {
	if (ui->services == NULL || ui->services->root == NULL) {
		return;
	}
	if (visible) {
		lv_obj_remove_flag(ui->services->root, LV_OBJ_FLAG_HIDDEN);
		if (ui->pointer != NULL && ui->services->group != NULL) {
			lv_indev_set_group(ui->pointer, ui->services->group);
		}
	} else {
		lv_obj_add_flag(ui->services->root, LV_OBJ_FLAG_HIDDEN);
	}
}

void kx_ui_services_hide(struct kx_ui *ui) {
	if (ui->services != NULL && ui->services->root != NULL) {
		lv_obj_add_flag(ui->services->root, LV_OBJ_FLAG_HIDDEN);
	}
}

void kx_ui_services_update(struct kx_ui *ui) {
	struct kx_service_mgr *mgr = ui->services;
	if (mgr == NULL || mgr->root == NULL) {
		return;
	}
	mgr->shown_count = mgr->count;
	int pages = (mgr->shown_count + KX_UI_SERVICE_ROWS - 1) /
		KX_UI_SERVICE_ROWS;
	if (pages < 1) pages = 1;
	if (mgr->page >= pages) mgr->page = pages - 1;
	if (mgr->page < 0) mgr->page = 0;
	int page_start = mgr->page * KX_UI_SERVICE_ROWS;
	int page_count = mgr->shown_count - page_start;
	if (page_count > KX_UI_SERVICE_ROWS) page_count = KX_UI_SERVICE_ROWS;
	if (page_count < 0) page_count = 0;
	if (mgr->focus >= page_count) {
		mgr->focus = page_count > 0 ? page_count - 1 : 0;
	}
	if (mgr->focus < 0) mgr->focus = 0;

	for (int slot = 0; slot < KX_UI_SERVICE_ROWS; slot++) {
		int index = page_start + slot;
		if (index >= mgr->shown_count) {
			lv_obj_add_flag(mgr->rows[slot], LV_OBJ_FLAG_HIDDEN);
			continue;
		}
		lv_obj_remove_flag(mgr->rows[slot], LV_OBJ_FLAG_HIDDEN);
		struct kx_service_entry *entry = &mgr->entries[index];
		lv_label_set_text(mgr->names[slot], entry->name);
		char subtitle[128];
		snprintf(subtitle, sizeof(subtitle), "%s · 端口 %d",
			entry->unit, entry->port);
		lv_label_set_text(mgr->subs[slot], subtitle);
		if (!entry->installed) {
			lv_label_set_text(mgr->actions[slot], "未安装");
			lv_obj_set_style_text_color(mgr->actions[slot],
				lv_color_hex(COLOR_WARN), 0);
		} else {
			lv_label_set_text_fmt(mgr->actions[slot], "%s · %s",
				entry->active ? "运行" : "停止",
				entry->enabled ? "自启" : "手动");
			lv_obj_set_style_text_color(mgr->actions[slot],
				lv_color_hex(entry->active ? COLOR_OK : COLOR_MUTED), 0);
		}
	}
	if (page_count > 0 && mgr->group != NULL) {
		lv_group_focus_obj(mgr->rows[mgr->focus]);
	}

	lv_label_set_text_fmt(mgr->hint, "%d 项服务 · 第 %d/%d 页",
		mgr->shown_count, mgr->page + 1, pages);
	if (mgr->error[0] != '\0') {
		lv_label_set_text(mgr->status, mgr->error);
		lv_obj_set_style_text_color(mgr->status,
			lv_color_hex(COLOR_WARN), 0);
	} else {
		struct kx_service_entry *entry = focused_entry(mgr);
		if (entry != NULL) {
			if (entry->installed) {
				lv_label_set_text_fmt(mgr->status, "%s · %s",
					entry->description, mgr->message);
			} else {
				lv_label_set_text_fmt(mgr->status,
					"%s · 未安装，软件包 %s", entry->description,
					entry->package);
			}
		} else {
			lv_label_set_text(mgr->status, mgr->message);
		}
		lv_obj_set_style_text_color(mgr->status,
			lv_color_hex(COLOR_MUTED), 0);
	}
	lv_label_set_text_fmt(mgr->footer,
		"A 启动/停止  Y 开机自启  X 刷新  B 返回%s",
		mgr->busy ? "  ·  操作进行中" : "");
}

void kx_ui_services_reload(struct kx_server *server) {
	struct kx_ui *ui = server->focused_output != NULL
		? server->focused_output->ui : NULL;
	if (ui == NULL || ui->services == NULL) {
		return;
	}
	read_services(ui->services);
	kx_ui_services_update(ui);
}

void kx_ui_services_poll(struct kx_ui *ui) {
	struct kx_service_mgr *mgr = ui->services;
	if (mgr == NULL || !ui->services_open) {
		return;
	}
	uint64_t now = lv_tick_get();
	uint64_t interval = mgr->busy ? 500 : 1500;
	if (now - mgr->last_poll < interval) {
		return;
	}
	mgr->last_poll = now;
	read_services(mgr);
	if (mgr->busy) {
		struct kx_service_entry *entry =
			find_entry(mgr, mgr->pending_id);
		if (entry == NULL || target_reached(entry,
				mgr->pending_action)) {
			mgr->busy = false;
			if (entry != NULL) {
				snprintf(mgr->message, sizeof(mgr->message),
					"%s %s", entry->name,
					mgr->pending_action == KX_SERVICE_START
						? "已启动"
						: mgr->pending_action == KX_SERVICE_STOP
							? "已停止"
							: mgr->pending_action ==
								KX_SERVICE_ENABLE
								? "已设为开机启用"
								: "已设为开机禁用");
				kx_ui_toast(ui->server, mgr->message);
			}
		} else if (now - mgr->busy_since > 8000) {
			mgr->busy = false;
			snprintf(mgr->error, sizeof(mgr->error),
				"服务操作超时，请检查 systemd 状态");
			kx_ui_toast(ui->server, "服务操作超时");
		}
	}
	kx_ui_services_update(ui);
}

bool kx_ui_services_key(struct kx_ui *ui, enum kx_btn button, bool pressed) {
	struct kx_service_mgr *mgr = ui->services;
	if (mgr == NULL || !ui->services_open) {
		return false;
	}
	if (!pressed) {
		return true;
	}
	if (mgr->busy && (button == KX_BTN_A || button == KX_BTN_Y ||
			button == KX_BTN_X)) {
		kx_ui_toast(ui->server, "服务操作仍在进行");
		return true;
	}
	int pages = (mgr->shown_count + KX_UI_SERVICE_ROWS - 1) /
		KX_UI_SERVICE_ROWS;
	if (pages < 1) pages = 1;
	int page_start = mgr->page * KX_UI_SERVICE_ROWS;
	int page_count = mgr->shown_count - page_start;
	if (page_count > KX_UI_SERVICE_ROWS) page_count = KX_UI_SERVICE_ROWS;
	if (page_count < 0) page_count = 0;
	switch (button) {
	case KX_BTN_UP:
		if (mgr->focus > 0) {
			mgr->focus--;
		} else if (mgr->page > 0) {
			mgr->page--;
			int previous = mgr->shown_count - mgr->page *
				KX_UI_SERVICE_ROWS;
			mgr->focus = previous < KX_UI_SERVICE_ROWS
				? previous - 1 : KX_UI_SERVICE_ROWS - 1;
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
		toggle_active(mgr);
		break;
	case KX_BTN_Y:
		toggle_enabled(mgr);
		break;
	case KX_BTN_X:
		mgr->error[0] = '\0';
		read_services(mgr);
		snprintf(mgr->message, sizeof(mgr->message), "已刷新服务状态");
		break;
	case KX_BTN_B:
		kx_ui_services_show(ui->server, false,
			ui->services_return_settings);
		return true;
	default:
		break;
	}
	kx_ui_services_update(ui);
	return true;
}

void kx_ui_services_show(struct kx_server *server, bool open,
		bool from_settings) {
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL) {
		return;
	}
	struct kx_ui *ui = output->ui;
	if (ui->game_mode && open) {
		return;
	}
	if (open == ui->services_open) {
		return;
	}
	if (open) {
		ui->services_open = true;
		ui->services_return_settings = from_settings;
		ui->launcher_open = false;
		ui->settings_open = false;
		ui->appmgr_open = false;
		ui->power_open = false;
		ui->home_visible = false;
		ui->pointer_down = false;
		if (ui->services != NULL) {
			ui->services->page = 0;
			ui->services->focus = 0;
			ui->services->error[0] = '\0';
			snprintf(ui->services->message,
				sizeof(ui->services->message),
				"按 A 启动或停止");
			read_services(ui->services);
			if (ui->pointer != NULL && ui->services->group != NULL) {
				lv_indev_set_group(ui->pointer,
					ui->services->group);
			}
		}
	} else {
		ui->services_open = false;
		if (from_settings) {
			ui->settings_open = true;
			if (ui->pointer != NULL && ui->settings_group != NULL) {
				lv_indev_set_group(ui->pointer,
					ui->settings_group);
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

bool kx_ui_services_action(struct kx_server *server, const char *id,
		enum kx_service_action action) {
	if (!safe_id(id)) {
		return false;
	}
	struct kx_ui *ui = server->focused_output != NULL
		? server->focused_output->ui : NULL;
	if (ui == NULL || ui->services == NULL) {
		return false;
	}
	struct kx_service_entry *entry = find_entry(ui->services, id);
	if (entry == NULL || !entry->installed) {
		return false;
	}
	char command[256];
	snprintf(command, sizeof(command), "keynux-service %s %s",
		action_name(action), id);
	kx_spawn(command);
	ui->services->busy = true;
	ui->services->busy_since = lv_tick_get();
	ui->services->pending_action = action;
	snprintf(ui->services->pending_id,
		sizeof(ui->services->pending_id), "%s", id);
	snprintf(ui->services->message, sizeof(ui->services->message),
		"%s %s", action_verb(action), entry->name);
	kx_ui_services_update(ui);
	return true;
}

void kx_ui_get_services_state(struct kx_server *server,
		struct kx_ui_services_state *state) {
	if (state == NULL) {
		return;
	}
	memset(state, 0, sizeof(*state));
	struct kx_output *output = server->focused_output;
	if (output == NULL || output->ui == NULL || output->ui->game_mode) {
		return;
	}
	struct kx_ui *ui = output->ui;
	state->open = ui->services_open;
	if (ui->services == NULL) {
		return;
	}
	state->focus = ui->services->focus;
	state->count = ui->services->shown_count;
	state->page = ui->services->page;
	int pages = (ui->services->shown_count + KX_UI_SERVICE_ROWS - 1) /
		KX_UI_SERVICE_ROWS;
	state->pages = pages > 0 ? pages : 1;
	state->busy = ui->services->busy;
	struct kx_service_entry *entry = focused_entry(ui->services);
	if (entry != NULL) {
		snprintf(state->id, sizeof(state->id), "%s", entry->id);
		state->active = entry->active;
		state->enabled = entry->enabled;
		state->installed = entry->installed;
	}
	snprintf(state->message, sizeof(state->message), "%s",
		ui->services->message);
}
