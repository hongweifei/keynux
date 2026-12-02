/* Keynux 桌面界面：所有可见 UI 由 LVGL 统一渲染 */
#pragma once

#include <stdbool.h>

struct kx_server;
struct kx_output;
struct kx_ui;

#include "keynux/input.h"

void kx_ui_init(const char *font_path);
struct kx_ui *kx_ui_create(struct kx_server *server, struct kx_output *output);
void kx_ui_destroy(struct kx_ui *ui);

/* 窗口、标签或输出尺寸变化后调用 */
void kx_ui_update(struct kx_ui *ui);
void kx_ui_update_all(struct kx_server *server);
/* 让 LVGL 跑一次定时器并提交脏表面；截图前也会调用 */
void kx_ui_tick(struct kx_server *server);
void kx_ui_flush(struct kx_server *server);

/* 顶栏状态文案，2 秒后恢复 */
void kx_ui_toast(struct kx_server *server, const char *text);

/* 游戏直通：隐藏顶栏、首页与启动器，让窗口独占输出 */
void kx_ui_set_game_mode(struct kx_ui *ui, bool enabled);

/* 启动器属于当前聚焦输出 */
bool kx_ui_launcher_is_open(struct kx_server *server);

/* 应用管理：浏览清单、安装、卸载与任务状态。 */
void kx_ui_appmgr_show(struct kx_server *server, bool open,
	bool from_settings);
void kx_ui_appmgr_reload(struct kx_server *server);
bool kx_ui_appmgr_action(struct kx_server *server, const char *package,
	bool remove);
struct kx_ui_appmgr_state {
	bool open;
	int focus;
	int count;
	int page;
	int pages;
	bool busy;
	bool installed_only;
	char state[16];
	char message[160];
};
void kx_ui_get_appmgr_state(struct kx_server *server,
	struct kx_ui_appmgr_state *state);

/* 网络服务：按登记表启停 systemd 单元并管理开机自启。 */
enum kx_service_action {
	KX_SERVICE_START = 0,
	KX_SERVICE_STOP,
	KX_SERVICE_ENABLE,
	KX_SERVICE_DISABLE,
};

void kx_ui_services_show(struct kx_server *server, bool open,
	bool from_settings);
void kx_ui_services_reload(struct kx_server *server);
bool kx_ui_services_action(struct kx_server *server, const char *id,
	enum kx_service_action action);
struct kx_ui_services_state {
	bool open;
	int focus;
	int count;
	int page;
	int pages;
	bool busy;
	char id[16];
	bool active;
	bool enabled;
	bool installed;
	char message[160];
};
void kx_ui_get_services_state(struct kx_server *server,
	struct kx_ui_services_state *state);

/* 启动器、设置、应用管理、网络服务、电源菜单或首页已接管键盘。 */
bool kx_ui_captures_keyboard(struct kx_server *server);
void kx_ui_launcher_toggle(struct kx_server *server);
/* games=true 打开游戏库，false 打开应用列表；已打开时直接切换。 */
void kx_ui_launcher_show(struct kx_server *server, bool games);
void kx_ui_launcher_reload(struct kx_server *server);

/* 启动器状态，供 keynuxctl state 与自动测试读取 */
struct kx_ui_launcher_state {
	bool open;
	int page;
	int focus;
	int count;
	int total;
	int pages;
	bool games;
};
void kx_ui_get_launcher_state(struct kx_server *server,
	struct kx_ui_launcher_state *state);

/* 设置中心属于当前聚焦输出，关闭后返回启动器。 */
void kx_ui_settings_show(struct kx_server *server, bool open);
struct kx_ui_settings_state {
	bool open;
	int focus;
	int count;
};
void kx_ui_get_settings_state(struct kx_server *server,
	struct kx_ui_settings_state *state);

/* 电源菜单：休眠、重启、关机；关闭后回到原界面。 */
void kx_ui_power_show(struct kx_server *server, bool open);
void kx_ui_power_toggle(struct kx_server *server);
struct kx_ui_power_state {
	bool open;
	int focus;
	int count;
};
void kx_ui_get_power_state(struct kx_server *server,
	struct kx_ui_power_state *state);

/* 返回 true 表示按键被界面消费，不再送给应用 */
bool kx_ui_handle_button(struct kx_server *server, enum kx_btn button,
	bool pressed);
/* 鼠标落在界面覆盖层时由 server 先交给界面；返回 true 表示消费 */
bool kx_ui_pointer_button(struct kx_server *server, bool pressed);
bool kx_ui_pointer_contains(struct kx_server *server, double x, double y);
