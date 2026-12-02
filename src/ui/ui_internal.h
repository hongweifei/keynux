#pragma once

#include "keynux/core.h"
#include "keynux/ui.h"

#include <stdint.h>

#include <lvgl.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_scene.h>

#define KX_UI_BAR_HEIGHT KX_BAR_HEIGHT
#define KX_UI_FONT_BODY 16
#define KX_UI_FONT_SMALL 12
#define KX_UI_FONT_TITLE 24
#define KX_UI_FONT_HERO 40
#define KX_UI_FONT_BODY_HD 24
#define KX_UI_FONT_SMALL_HD 18
#define KX_UI_FONT_TITLE_HD 36
#define KX_UI_FONT_HERO_HD 60
#define KX_UI_MAX_APPS 96
#define KX_UI_PAGE_SIZE 9
#define KX_UI_SETTINGS_ROWS 9
#define KX_UI_SERVICE_ROWS 5
#define KX_UI_MAX_SERVICES 12
#define KX_UI_POWER_ROWS 3
#define KX_UI_SETTINGS_EXEC "__keynux_settings__"
#define KX_UI_APPMGR_EXEC "__keynux_appmgr__"

struct kx_ui_surface;
struct kx_appmgr;
struct kx_service_mgr;

enum kx_launcher_mode {
	KX_LAUNCHER_APPS,
	KX_LAUNCHER_GAMES,
};

struct kx_app {
	char name[64];
	char exec[384];
	char comment[96];
	char profile[32];
};

struct kx_app_list {
	struct kx_app apps[KX_UI_MAX_APPS];
	int count;
};

struct kx_ui {
	struct kx_server *server;
	struct kx_output *output;

	int width;
	int height;
	int content_height;
	bool hd;
	lv_font_t *font_body;
	lv_font_t *font_small;
	lv_font_t *font_title;
	lv_font_t *font_hero;

	struct wlr_scene_tree *tree;
	struct kx_ui_surface *bar_surface;
	struct kx_ui_surface *overlay_surface;
	lv_display_t *bar_display;
	lv_display_t *overlay_display;

	lv_obj_t *bar_root;
	lv_obj_t *tabs;
	lv_obj_t *clock;
	lv_obj_t *status;
	lv_obj_t *sys;
	lv_obj_t *battery;
	uint64_t sys_last_ms;
	char sys_text[32];
	char battery_text[16];
	lv_obj_t *overlay_root;
	lv_obj_t *home;
	lv_obj_t *launcher;
	lv_obj_t *launcher_grid;
	lv_obj_t *launcher_title;
	lv_obj_t *launcher_hint;
	lv_obj_t *launcher_footer;
	lv_obj_t *cards[KX_UI_PAGE_SIZE];
	int card_count;
	lv_obj_t *settings;
	lv_obj_t *settings_list;
	lv_obj_t *settings_rows[KX_UI_SETTINGS_ROWS];
	lv_obj_t *settings_values[KX_UI_SETTINGS_ROWS];
	int settings_focus;

	struct kx_appmgr *appmgr;
	struct kx_service_mgr *services;

	lv_obj_t *power;
	lv_obj_t *power_list;
	lv_obj_t *power_detail;
	lv_obj_t *power_rows[KX_UI_POWER_ROWS];
	lv_obj_t *power_values[KX_UI_POWER_ROWS];
	int power_focus;
	int power_confirm;
	uint64_t power_last_ms;

	lv_group_t *group;
	lv_group_t *settings_group;
	lv_group_t *services_group;
	lv_group_t *power_group;
	lv_indev_t *pointer;

	bool launcher_open;
	bool settings_open;
	bool appmgr_open;
	bool appmgr_return_settings;
	bool services_open;
	bool services_return_settings;
	bool power_open;
	bool home_visible;
	enum kx_launcher_mode launcher_mode;
	bool pointer_down;
	bool game_mode;
	uint64_t toast_until;
	char toast[80];
	int page;
	int focus;

	/* 仅在内容签名变化时重建列表，焦点移动只更新选中态。 */
	uint64_t bar_signature;
	bool bar_signature_valid;
	uint64_t launcher_signature;
	bool launcher_signature_valid;
	uint64_t games_signature;
	bool games_signature_valid;
};

/* ui_theme.c */
void kx_theme_init(const char *font_path);
void kx_theme_finish(void);
extern lv_font_t *kx_font_body;
extern lv_font_t *kx_font_small;
extern lv_font_t *kx_font_title;
extern lv_font_t *kx_font_hero;
extern lv_font_t *kx_font_body_hd;
extern lv_font_t *kx_font_small_hd;
extern lv_font_t *kx_font_title_hd;
extern lv_font_t *kx_font_hero_hd;

/* ui_surface.c */
struct kx_ui_surface *kx_ui_surface_create(struct wlr_scene_tree *tree,
	int width, int height, int x, int y);
void kx_ui_surface_destroy(struct kx_ui_surface *surface);
void kx_ui_surface_damage(struct kx_ui_surface *surface,
	int x1, int y1, int x2, int y2);
void kx_ui_surface_commit(struct kx_ui_surface *surface);
uint32_t *kx_ui_surface_pixels(struct kx_ui_surface *surface);
void kx_ui_surface_set_visible(struct kx_ui_surface *surface, bool visible);

/* ui_apps.c */
struct kx_app_list *kx_apps_get(void);
void kx_apps_reload(void);

/* ui_bar.c */
void kx_ui_bar_build(struct kx_ui *ui);
void kx_ui_bar_update(struct kx_ui *ui);
void kx_ui_bar_clock(struct kx_ui *ui);
void kx_ui_bar_system(struct kx_ui *ui);

/* ui_overlay.c */
void kx_ui_overlay_build(struct kx_ui *ui);
void kx_ui_overlay_update(struct kx_ui *ui);
bool kx_ui_overlay_key(struct kx_ui *ui, enum kx_btn button, bool pressed);
void kx_ui_overlay_launch(struct kx_ui *ui);

/* ui_settings.c */
void kx_ui_settings_build(struct kx_ui *ui);
void kx_ui_settings_update(struct kx_ui *ui);
bool kx_ui_settings_key(struct kx_ui *ui, enum kx_btn button, bool pressed);

/* ui_appmgr.c */
void kx_ui_appmgr_build(struct kx_ui *ui);
void kx_ui_appmgr_destroy(struct kx_ui *ui);
void kx_ui_appmgr_update(struct kx_ui *ui);
void kx_ui_appmgr_hide(struct kx_ui *ui);
void kx_ui_appmgr_visible(struct kx_ui *ui, bool visible);
bool kx_ui_appmgr_key(struct kx_ui *ui, enum kx_btn button, bool pressed);
void kx_ui_appmgr_poll(struct kx_ui *ui);

/* ui_services.c */
void kx_ui_services_build(struct kx_ui *ui);
void kx_ui_services_destroy(struct kx_ui *ui);
void kx_ui_services_update(struct kx_ui *ui);
void kx_ui_services_hide(struct kx_ui *ui);
void kx_ui_services_visible(struct kx_ui *ui, bool visible);
bool kx_ui_services_key(struct kx_ui *ui, enum kx_btn button, bool pressed);
void kx_ui_services_poll(struct kx_ui *ui);

/* ui_power.c */
void kx_ui_power_build(struct kx_ui *ui);
void kx_ui_power_update(struct kx_ui *ui);
bool kx_ui_power_key(struct kx_ui *ui, enum kx_btn button, bool pressed);

/* ui.c */
struct kx_ui *kx_ui_for_output(struct kx_output *output);
