/* 窗口对象：同时承载 Wayland 与 X11 客户端 */
#pragma once

#include "keynux/core.h"

#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/xwayland.h>
#include <wlr/util/box.h>

struct kx_view {
	struct kx_server *server;
	struct wl_list link;
	struct wl_list output_link;   /* 所属输出的窗口列表 */

	/* 场景树：tree 为容器，content 放客户端真实表面，scaled 放缩放快照 */
	struct wlr_scene_tree *tree;
	struct wlr_scene_tree *content;
	struct wlr_scene_buffer *scaled;
	struct wlr_scene_rect *frame[4];

	struct wlr_xdg_toplevel *xdg_toplevel;
	struct wlr_xwayland_surface *xwayland_surface;
	struct wlr_surface *surface;

	struct kx_output *output;     /* 所属输出，映射时确定 */
	struct wlr_box geom;          /* 全局布局坐标系中的位置与尺寸 */
	struct wlr_box float_geom;    /* 鼠标拖拽后的浮动几何 */
	struct wlr_box game_geom;     /* 进入游戏模式前的几何 */
	bool floating;                /* 拖拽或缩放后脱离平铺 */
	bool fullscreen;              /* 游戏直通：铺满输出并绕过桌面层 */
	enum kx_scale_mode scale_mode;
	enum kx_scale_mode game_scale; /* 进入游戏模式前的缩放模式 */
	bool game_saved_floating;      /* 进入游戏模式前的浮动状态 */

	bool mapped;
	bool active;
	bool linked;                  /* 是否挂在 server->views 上 */
	bool output_linked;           /* 是否挂在 output->views 上 */
	bool ime_window;              /* 输入法自身窗口，不进入布局与焦点 */
	bool ime_hidden;              /* 输入法窗口铺满输出时保持隐藏，避免黑层 */
	bool wants_pointer;           /* 客户端设置过光标，说明期望鼠标交互 */
	bool title_dirty;
	bool configured;              /* 是否已下发过首次尺寸 */

	int label;                    /* 稳定标签号，顶栏用它排序显示 */
	int req_width;                /* 客户端最近一次请求的尺寸 */
	int req_height;

	char title[160];
	char app_id[96];

	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener set_title;
	struct wl_listener set_app_id;
	struct wl_listener request_fullscreen;
	struct wl_listener map_request;
	struct wl_listener resource_destroy;

	bool xdg_listeners;
	bool xwl_listeners;
	bool surface_listeners;
	bool torn_down;
};

struct kx_view *kx_view_create_xdg(struct kx_server *server,
	struct wlr_xdg_toplevel *toplevel);
struct kx_view *kx_view_create_xwayland(struct kx_server *server,
	struct wlr_xwayland_surface *xsurface);

/* 重新判定窗口角色；输入法窗口会被移出布局并放入输入法层。 */
void kx_view_refresh_role(struct kx_view *view);
/* 输入法 override-redirect 表面直接进入输入法层，不建立窗口对象。 */
void kx_view_create_ime_overlay(struct kx_server *server,
	struct wlr_surface *surface, int x, int y, int width, int height);

void kx_view_activate(struct kx_view *view, bool active);
void kx_view_close(struct kx_view *view);
void kx_view_set_scale_mode(struct kx_view *view, enum kx_scale_mode mode);
void kx_view_apply_geometry(struct kx_view *view);
void kx_view_toggle_zoom(struct kx_view *view);
const char *kx_view_title(struct kx_view *view);
void kx_view_refresh_scale(struct kx_view *view);
void kx_view_destroy_scale(struct kx_view *view);
