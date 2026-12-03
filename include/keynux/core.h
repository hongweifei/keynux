/* Keynux 合成器全局状态：跨模块共享的运行时对象与配置。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wayland-server-core.h>

#include "keynux/device.h"

struct wlr_allocator;
struct wlr_backend;
struct wlr_compositor;
struct wlr_cursor;
struct wlr_output;
struct wlr_output_layout;
struct wlr_renderer;
struct wlr_scene;
struct wlr_scene_output_layout;
struct wlr_seat;
struct wlr_session;
struct wlr_surface;
struct wlr_viewporter;
struct wlr_xcursor_manager;
struct wlr_xdg_shell;
struct wlr_layer_shell_v1;
struct wlr_xdg_decoration_manager_v1;
struct wlr_xwayland;
struct wl_display;

struct kx_view;
struct kx_output;
struct kx_input;
struct kx_ipc;
struct kx_power;
struct kx_text_input;

#define KX_BAR_HEIGHT 28

enum kx_power_key_action {
	KX_POWER_KEY_MENU = 0,    /* 打开电源菜单 */
	KX_POWER_KEY_SUSPEND = 1, /* 直接休眠 */
};

enum kx_lid_action {
	KX_LID_SUSPEND = 0, /* 合盖后休眠 */
	KX_LID_IGNORE = 1,  /* 忽略合盖 */
};

enum kx_layout_mode {
	KX_LAYOUT_TABBED = 0, /* 新窗口进入新标签 */
	KX_LAYOUT_KIOSK = 1,  /* 单窗口独占，新窗口顶替旧窗口 */
};

enum kx_scale_mode {
	KX_SCALE_NATIVE = 0,  /* 客户端自行布局到 640x480 */
	KX_SCALE_FIT = 1,     /* 等比缩放并居中，保留黑边 */
	KX_SCALE_STRETCH = 2, /* 拉满输出，几何失真 */
};

struct kx_config {
	char *terminal;
	char *osk_command;
	char *ime_command;
	char *font_path;
	char *game_dirs;
	char *core_dir;
	char *keyboard_model;
	char *keyboard_layout;
	char *keyboard_variant;
	char *keyboard_options;
	int default_width;
	int default_height;
	enum kx_layout_mode layout_mode;
	enum kx_scale_mode scale_mode;
	double pointer_deadzone;
	double pointer_curve;
	double pointer_max_speed;
	int pointer_tap_hold_ms;
	bool swap_xy;
	enum kx_power_key_action power_key_action;
	enum kx_lid_action lid_action;
	int lid_suspend_delay_ms;
	int low_battery_percent;
	int critical_battery_percent;
};

struct kx_server {
	struct wl_display *display;
	struct wlr_backend *backend;
	struct wlr_session *session;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_compositor *compositor;

	struct wlr_scene *scene;
	struct wlr_scene_tree *view_tree;    /* 窗口层 */
	struct wlr_scene_tree *layer_tree;   /* layer-shell（屏幕键盘等） */
	struct wlr_scene_tree *ime_tree;     /* 输入法候选窗 */
	struct wlr_scene_tree *overlay_tree; /* 桌面界面、启动器、未管理表面 */
	struct wlr_scene_output_layout *scene_layout;
	struct wlr_scene_output *primary_scene_output;
	struct wlr_output_layout *output_layout;

	struct wlr_xdg_shell *xdg_shell;
	struct wlr_layer_shell_v1 *layer_shell;
	struct wlr_xdg_decoration_manager_v1 *decoration_manager;
	struct wlr_viewporter *viewporter;
	struct wlr_xwayland *xwayland;
	struct wlr_seat *seat;
	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;

	struct kx_config config;
	struct kx_device device;
	struct kx_output *primary_output;
	struct kx_output *focused_output;
	struct kx_input *input;
	struct kx_ipc *ipc;
	struct kx_power *power;
	struct kx_text_input *text_input;

	struct wl_list views;     /* kx_view.link，全局窗口顺序 */
	struct wl_list outputs;   /* kx_output.link */
	struct wl_list keyboards; /* kx_keyboard.link */
	struct kx_view *active;
	struct kx_view *game_view; /* 游戏直通窗口，NULL 表示未进入游戏模式 */
	bool game_mode;
	int view_count;

	/* 鼠标拖拽：0 无，1 移动，2 缩放 */
	struct kx_view *drag_view;
	int drag_mode;
	int drag_start_x;
	int drag_start_y;
	int drag_geom_x;
	int drag_geom_y;
	int drag_geom_w;
	int drag_geom_h;

	enum kx_layout_mode layout_mode;
	bool osk_visible;
	int osk_height;
	struct wlr_layer_surface_v1 *osk_layer; /* layer-shell 底部图层高度，用于让顶栏与提示避开键盘 */
	bool shutting_down;

	struct wl_listener new_output;
	struct wl_listener new_input;
	struct wl_listener new_xdg_toplevel;
	struct wl_listener new_popup;
	struct wl_listener new_layer_surface;
	struct wl_listener new_toplevel_decoration;
	struct wl_listener new_xwayland_surface;
	struct wl_listener xwayland_ready;
	struct wl_listener request_set_cursor;
	struct wl_listener request_set_selection;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;
	struct wl_listener new_virtual_keyboard;
	struct wl_event_source *ui_timer;

	char last_hit[32];
	int last_hit_x, last_hit_y;
	bool headless; /* 无显示设备时用于开发与自动化验证 */
	bool nested;   /* 作为 Wayland 客户端嵌套运行，用于桌面环境预览 */
};
