/* 电源管理：从 sysfs 汇总电池与充电状态，驱动顶栏、电源菜单、
 * 合盖休眠与低电量策略。系统动作统一交给 logind。 */
#include "keynux/core.h"
#include "keynux/input.h"
#include "keynux/power.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_switch.h>
#include <wlr/util/log.h>

#define KX_POWER_DEFAULT_SYSFS "/sys/class/power_supply"
#define KX_POWER_POLL_MS 5000
#define KX_POWER_CRITICAL_DELAY_MS 30000

struct kx_power_switch {
	struct wl_list link;
	struct kx_power *power;
	struct wlr_switch *wlr_switch;
	struct wl_listener toggle;
	struct wl_listener destroy;
};

struct kx_power {
	struct kx_server *server;
	struct kx_power_status status;
	struct wl_event_source *poll_timer;
	struct wl_event_source *lid_timer;
	struct wl_event_source *critical_timer;
	struct wl_list switches;
	char last_action[16];
	char notice[80];
	bool notice_pending;
	bool low_warned;
	bool critical_scheduled;
};

static bool read_text(const char *directory, const char *name, char *out,
		size_t size) {
	char path[512];
	int length = snprintf(path, sizeof(path), "%s/%s", directory, name);
	if (length <= 0 || (size_t)length >= sizeof(path)) {
		return false;
	}
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return false;
	}
	if (fgets(out, (int)size, file) == NULL) {
		fclose(file);
		return false;
	}
	fclose(file);
	char *end = out + strlen(out);
	while (end > out && (end[-1] == '\n' || end[-1] == '\r' ||
			end[-1] == ' ' || end[-1] == '\t')) {
		*--end = '\0';
	}
	return true;
}

static bool read_int(const char *directory, const char *name, long *value) {
	char text[64];
	if (!read_text(directory, name, text, sizeof(text))) {
		return false;
	}
	char *end = NULL;
	errno = 0;
	long parsed = strtol(text, &end, 10);
	if (errno != 0 || end == text) {
		return false;
	}
	*value = parsed;
	return true;
}

static bool supply_is_ac(const char *type) {
	return strcmp(type, "Mains") == 0 || strcmp(type, "USB") == 0 ||
		strcmp(type, "USB_C") == 0 || strcmp(type, "USB_CDP") == 0 ||
		strcmp(type, "USB_DCP") == 0 || strcmp(type, "USB_ACA") == 0 ||
		strcmp(type, "Wireless") == 0;
}

static enum kx_power_battery_state parse_state(const char *text) {
	if (strcmp(text, "Charging") == 0) {
		return KX_POWER_BATTERY_CHARGING;
	}
	if (strcmp(text, "Discharging") == 0) {
		return KX_POWER_BATTERY_DISCHARGING;
	}
	if (strcmp(text, "Full") == 0) {
		return KX_POWER_BATTERY_FULL;
	}
	if (strcmp(text, "Not charging") == 0) {
		return KX_POWER_BATTERY_IDLE;
	}
	return KX_POWER_BATTERY_UNKNOWN;
}

static int battery_capacity(const char *directory) {
	long capacity = -1;
	if (read_int(directory, "capacity", &capacity)) {
		if (capacity < 0) {
			return -1;
		}
		if (capacity > 100) {
			capacity = 100;
		}
		return (int)capacity;
	}

	long now = 0;
	long full = 0;
	if (read_int(directory, "energy_now", &now) &&
			read_int(directory, "energy_full", &full) && full > 0) {
		return (int)(now * 100 / full);
	}
	if (read_int(directory, "charge_now", &now) &&
			read_int(directory, "charge_full", &full) && full > 0) {
		return (int)(now * 100 / full);
	}
	return -1;
}

static int battery_seconds(const char *directory,
		enum kx_power_battery_state state) {
	long now = 0;
	long full = 0;
	long rate = 0;
	bool energy = read_int(directory, "energy_now", &now) &&
		read_int(directory, "energy_full", &full);
	if (!energy) {
		energy = read_int(directory, "charge_now", &now) &&
			read_int(directory, "charge_full", &full);
	}
	if (!energy || full <= 0) {
		return -1;
	}
	if (state == KX_POWER_BATTERY_DISCHARGING) {
		if (!read_int(directory, "power_now", &rate) || rate <= 0) {
			if (!read_int(directory, "current_now", &rate) || rate <= 0) {
				return -1;
			}
		}
		if (rate <= 0) {
			return -1;
		}
		return (int)(now * 3600 / rate);
	}
	if (state == KX_POWER_BATTERY_CHARGING) {
		long remaining = full - now;
		if (remaining <= 0) {
			return 0;
		}
		if (!read_int(directory, "power_now", &rate) || rate <= 0) {
			if (!read_int(directory, "current_now", &rate) || rate <= 0) {
				return -1;
			}
		}
		if (rate <= 0) {
			return -1;
		}
		return (int)(remaining * 3600 / rate);
	}
	return -1;
}

static const char *power_sysfs_root(void) {
	const char *override = getenv("KEYNUX_POWER_SYSFS");
	if (override != NULL && *override != '\0') {
		return override;
	}
	return KX_POWER_DEFAULT_SYSFS;
}

static void scan_supplies(struct kx_power_status *status) {
	DIR *directory = opendir(power_sysfs_root());
	if (directory == NULL) {
		return;
	}

	char battery_path[512] = "";
	int capacity = -1;
	enum kx_power_battery_state state = KX_POWER_BATTERY_UNKNOWN;
	bool ac_online = false;

	struct dirent *entry;
	while ((entry = readdir(directory)) != NULL) {
		if (entry->d_name[0] == '.') {
			continue;
		}
		char path[512];
		int length = snprintf(path, sizeof(path), "%s/%s",
			power_sysfs_root(), entry->d_name);
		if (length <= 0 || (size_t)length >= sizeof(path)) {
			continue;
		}
		char type[32] = "";
		if (!read_text(path, "type", type, sizeof(type))) {
			continue;
		}
		if (supply_is_ac(type)) {
			long online = 0;
			if (read_int(path, "online", &online) && online == 1) {
				ac_online = true;
			}
			continue;
		}
		if (strcmp(type, "Battery") != 0 || battery_path[0] != '\0') {
			continue;
		}
		char text[32] = "";
		if (read_text(path, "status", text, sizeof(text))) {
			state = parse_state(text);
		}
		capacity = battery_capacity(path);
		snprintf(battery_path, sizeof(battery_path), "%s", path);
	}
	closedir(directory);

	status->ac_online = ac_online;
	status->battery_present = battery_path[0] != '\0';
	status->capacity = capacity;
	status->battery_state = state;
	status->seconds_left = battery_path[0] != '\0'
		? battery_seconds(battery_path, state) : -1;

	if (status->battery_state == KX_POWER_BATTERY_CHARGING ||
			(status->battery_state == KX_POWER_BATTERY_FULL && ac_online)) {
		status->ac_online = true;
	}
}

const char *kx_power_battery_name(enum kx_power_battery_state state) {
	switch (state) {
	case KX_POWER_BATTERY_CHARGING:
		return "charging";
	case KX_POWER_BATTERY_DISCHARGING:
		return "discharging";
	case KX_POWER_BATTERY_FULL:
		return "full";
	case KX_POWER_BATTERY_IDLE:
		return "idle";
	default:
		return "unknown";
	}
}

const char *kx_power_action_name(enum kx_power_action action) {
	switch (action) {
	case KX_POWER_SUSPEND:
		return "suspend";
	case KX_POWER_REBOOT:
		return "reboot";
	default:
		return "poweroff";
	}
}

static int handle_critical_timer(void *data) {
	struct kx_power *power = data;
	power->critical_scheduled = false;
	wlr_log(WLR_INFO, "电量低于关机阈值，执行关机");
	kx_power_action(power->server, KX_POWER_OFF);
	return 0;
}

static void cancel_critical(struct kx_power *power) {
	if (power->critical_timer != NULL) {
		wl_event_source_timer_update(power->critical_timer, 0);
	}
	power->critical_scheduled = false;
}

static void set_notice(struct kx_power *power, const char *text) {
	snprintf(power->notice, sizeof(power->notice), "%s", text);
	power->notice_pending = true;
}

bool kx_power_take_notice(struct kx_power *power, char *out, size_t size) {
	if (power == NULL || out == NULL || size == 0 || !power->notice_pending) {
		return false;
	}
	snprintf(out, size, "%s", power->notice);
	power->notice_pending = false;
	return true;
}

static void evaluate_battery(struct kx_power *power,
		const struct kx_power_status *previous) {
	struct kx_server *server = power->server;
	const struct kx_power_status *status = &power->status;
	int low = server->config.low_battery_percent;
	int critical = server->config.critical_battery_percent;

	if (!status->battery_present || status->capacity < 0 ||
			status->battery_state != KX_POWER_BATTERY_DISCHARGING ||
			status->ac_online) {
		power->low_warned = false;
		cancel_critical(power);
		return;
	}

	if (critical > 0 && status->capacity <= critical) {
		if (!power->critical_scheduled) {
			power->critical_scheduled = true;
			if (power->critical_timer != NULL) {
				wl_event_source_timer_update(power->critical_timer,
					KX_POWER_CRITICAL_DELAY_MS);
			}
		}
		if (previous->capacity != status->capacity) {
			set_notice(power, "电量极低，30 秒后关机");
		}
		return;
	}

	if (low > 0 && status->capacity <= low) {
		if (!power->low_warned || previous->capacity != status->capacity) {
			power->low_warned = true;
			set_notice(power, "电量低，请及时充电");
		}
	} else {
		power->low_warned = false;
	}
}

void kx_power_poll(struct kx_power *power) {
	if (power == NULL) {
		return;
	}
	struct kx_power_status previous = power->status;
	scan_supplies(&power->status);
	evaluate_battery(power, &previous);
}

void kx_power_get_status(struct kx_power *power,
		struct kx_power_status *status) {
	if (status == NULL) {
		return;
	}
	if (power == NULL) {
		memset(status, 0, sizeof(*status));
		status->capacity = -1;
		status->seconds_left = -1;
		return;
	}
	*status = power->status;
}

const char *kx_power_last_action(struct kx_power *power) {
	return power != NULL ? power->last_action : "";
}

static bool spawn_action(enum kx_power_action action) {
	const char *verb = action == KX_POWER_SUSPEND ? "suspend"
		: action == KX_POWER_REBOOT ? "reboot" : "poweroff";
	pid_t pid = fork();
	if (pid < 0) {
		wlr_log_errno(WLR_ERROR, "无法创建电源动作进程");
		return false;
	}
	if (pid == 0) {
		execlp("loginctl", "loginctl", verb, (char *)NULL);
		_exit(127);
	}
	wlr_log(WLR_INFO, "已请求 logind 执行 %s", verb);
	return true;
}

bool kx_power_action(struct kx_server *server, enum kx_power_action action) {
	if (server == NULL || server->power == NULL) {
		return false;
	}
	struct kx_power *power = server->power;
	snprintf(power->last_action, sizeof(power->last_action), "%s",
		kx_power_action_name(action));

	const char *dry_run = getenv("KEYNUX_POWER_DRY_RUN");
	if (dry_run != NULL && *dry_run != '\0' && strcmp(dry_run, "0") != 0) {
		wlr_log(WLR_INFO, "电源动作 %s 处于预览模式，未调用 logind",
			kx_power_action_name(action));
		return true;
	}

	if (server->input != NULL) {
		kx_input_hide_osk(server->input);
	}
	return spawn_action(action);
}

static int handle_lid_timer(void *data) {
	struct kx_power *power = data;
	if (!power->status.lid_closed) {
		return 0;
	}
	wlr_log(WLR_INFO, "合盖延时结束，进入休眠");
	kx_power_action(power->server, KX_POWER_SUSPEND);
	return 0;
}

void kx_power_set_lid(struct kx_power *power, bool closed) {
	if (power == NULL || power->status.lid_closed == closed) {
		return;
	}
	power->status.lid_closed = closed;
	if (closed && power->server->config.lid_action == KX_LID_SUSPEND) {
		if (power->lid_timer != NULL) {
			wl_event_source_timer_update(power->lid_timer,
				power->server->config.lid_suspend_delay_ms);
		}
	} else if (power->lid_timer != NULL) {
		wl_event_source_timer_update(power->lid_timer, 0);
	}
}

static void handle_switch_toggle(struct wl_listener *listener, void *data) {
	struct kx_power_switch *item =
		wl_container_of(listener, item, toggle);
	struct wlr_switch_toggle_event *event = data;
	if (event->switch_type != WLR_SWITCH_TYPE_LID) {
		return;
	}
	kx_power_set_lid(item->power,
		event->switch_state == WLR_SWITCH_STATE_ON);
}

static void handle_switch_destroy(struct wl_listener *listener, void *data) {
	struct kx_power_switch *item =
		wl_container_of(listener, item, destroy);
	wl_list_remove(&item->toggle.link);
	wl_list_remove(&item->destroy.link);
	wl_list_remove(&item->link);
	free(item);
}

void kx_power_add_switch(struct kx_server *server,
		struct wlr_input_device *device) {
	if (server == NULL || server->power == NULL || device == NULL ||
			device->type != WLR_INPUT_DEVICE_SWITCH) {
		return;
	}
	struct kx_power_switch *item = calloc(1, sizeof(*item));
	if (item == NULL) {
		return;
	}
	item->power = server->power;
	item->wlr_switch = wlr_switch_from_input_device(device);
	item->toggle.notify = handle_switch_toggle;
	wl_signal_add(&item->wlr_switch->events.toggle, &item->toggle);
	item->destroy.notify = handle_switch_destroy;
	wl_signal_add(&device->events.destroy, &item->destroy);
	wl_list_insert(&server->power->switches, &item->link);
	wlr_log(WLR_INFO, "已接入开关设备 %s", device->name);
}

static int handle_poll_timer(void *data) {
	struct kx_power *power = data;
	kx_power_poll(power);
	return 0;
}

struct kx_power *kx_power_create(struct kx_server *server) {
	if (server == NULL) {
		return NULL;
	}
	struct kx_power *power = calloc(1, sizeof(*power));
	if (power == NULL) {
		return NULL;
	}
	power->server = server;
	power->status.capacity = -1;
	power->status.seconds_left = -1;
	wl_list_init(&power->switches);

	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	power->poll_timer = wl_event_loop_add_timer(loop, handle_poll_timer,
		power);
	if (power->poll_timer != NULL) {
		wl_event_source_timer_update(power->poll_timer, KX_POWER_POLL_MS);
	}
	power->lid_timer = wl_event_loop_add_timer(loop, handle_lid_timer,
		power);
	power->critical_timer = wl_event_loop_add_timer(loop,
		handle_critical_timer, power);

	kx_power_poll(power);
	return power;
}

void kx_power_destroy(struct kx_power *power) {
	if (power == NULL) {
		return;
	}
	if (power->poll_timer != NULL) {
		wl_event_source_remove(power->poll_timer);
	}
	if (power->lid_timer != NULL) {
		wl_event_source_remove(power->lid_timer);
	}
	if (power->critical_timer != NULL) {
		wl_event_source_remove(power->critical_timer);
	}
	struct kx_power_switch *item;
	struct kx_power_switch *temporary;
	wl_list_for_each_safe(item, temporary, &power->switches, link) {
		wl_list_remove(&item->toggle.link);
		wl_list_remove(&item->destroy.link);
		wl_list_remove(&item->link);
		free(item);
	}
	free(power);
}
