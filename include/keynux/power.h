/* 电源管理：电池与充电状态、电源键、合盖休眠与低电量策略。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

struct kx_server;
struct kx_power;
struct wlr_input_device;

enum kx_power_battery_state {
	KX_POWER_BATTERY_UNKNOWN = 0,
	KX_POWER_BATTERY_CHARGING,
	KX_POWER_BATTERY_DISCHARGING,
	KX_POWER_BATTERY_FULL,
	KX_POWER_BATTERY_IDLE,
};

enum kx_power_action {
	KX_POWER_SUSPEND = 0,
	KX_POWER_REBOOT,
	KX_POWER_OFF,
};

struct kx_power_status {
	bool battery_present;
	int capacity;              /* 0..100，未知为 -1 */
	enum kx_power_battery_state battery_state;
	bool ac_online;
	bool lid_closed;
	int seconds_left;          /* 预计可用或充满时间，未知为 -1 */
};

struct kx_power *kx_power_create(struct kx_server *server);
void kx_power_destroy(struct kx_power *power);

/* 重新读取 sysfs；定时器每 5 秒调用一次。 */
void kx_power_poll(struct kx_power *power);
void kx_power_get_status(struct kx_power *power,
	struct kx_power_status *status);

const char *kx_power_battery_name(enum kx_power_battery_state state);
const char *kx_power_action_name(enum kx_power_action action);

/* 执行电源动作；预览模式下只记录并返回，不调用 logind。 */
bool kx_power_action(struct kx_server *server, enum kx_power_action action);

/* 取出一次低电量提示；没有待显示内容时返回 false。 */
bool kx_power_take_notice(struct kx_power *power, char *out, size_t size);

/* 注册合盖开关；seat 收到 WLR_INPUT_DEVICE_SWITCH 时调用。 */
void kx_power_add_switch(struct kx_server *server,
	struct wlr_input_device *device);
void kx_power_set_lid(struct kx_power *power, bool closed);

/* 供 IPC 查询最近一次动作，未执行过为空串。 */
const char *kx_power_last_action(struct kx_power *power);
