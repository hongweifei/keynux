/* 会话状态序列化：把合成器、界面与电源状态汇总为一行 JSON。 */
#include "ipc/ipc_internal.h"

#include "keynux/core.h"
#include "keynux/input.h"
#include "keynux/layout.h"
#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/text_input.h"
#include "keynux/ui.h"
#include "keynux/view.h"

#include "util/buf.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>

static const char *scale_name(enum kx_scale_mode mode) {
	switch (mode) {
	case KX_SCALE_FIT:
		return "fit";
	case KX_SCALE_STRETCH:
		return "stretch";
	default:
		return "native";
	}
}

static const char *layout_name(enum kx_layout_mode mode) {
	return mode == KX_LAYOUT_KIOSK ? "kiosk" : "tabbed";
}

char *kx_ipc_state_build(struct kx_server *server) {
	struct kx_buf json = {0};
	struct kx_ui_launcher_state launcher;
	kx_ui_get_launcher_state(server, &launcher);
	struct kx_ui_settings_state settings;
	kx_ui_get_settings_state(server, &settings);
	struct kx_ui_appmgr_state apps;
	kx_ui_get_appmgr_state(server, &apps);
	struct kx_ui_services_state services;
	kx_ui_get_services_state(server, &services);
	struct kx_ui_power_state power_ui;
	kx_ui_get_power_state(server, &power_ui);
	struct kx_power_status power;
	kx_power_get_status(server->power, &power);
	struct kx_ime_state ime;
	kx_text_input_get_state(server, &ime);

	if (!kx_buf_addf(&json,
			"{\"ok\":true,\"views\":%d,\"layout\":\"%s\","
			"\"tabBar\":true,\"osk\":%s,\"pointer\":%s,"
			"\"cursorX\":%.1f,\"cursorY\":%.1f,"
			"\"device\":{\"id\":",
			server->view_count, layout_name(server->layout_mode),
			server->osk_visible ? "true" : "false",
			kx_input_pointer_mode(server->input) ? "true" : "false",
			server->cursor->x, server->cursor->y) ||
			!kx_buf_add_json_string(&json, server->device.id) ||
			!kx_buf_addf(&json, ",\"name\":") ||
			!kx_buf_add_json_string(&json, server->device.name) ||
			!kx_buf_addf(&json,
				",\"width\":%d,\"height\":%d,\"panel\":",
				server->device.width, server->device.height) ||
			!kx_buf_add_json_string(&json, server->device.panel) ||
			!kx_buf_addf(&json, ",\"stick\":%s},"
				"\"launcher\":{\"open\":%s,\"games\":%s,"
				"\"page\":%d,\"focus\":%d,\"count\":%d,"
				"\"total\":%d,\"pages\":%d},"
				"\"settings\":{\"open\":%s,\"focus\":%d,"
				"\"count\":%d},"
				"\"apps\":{\"open\":%s,\"focus\":%d,"
				"\"count\":%d,\"page\":%d,\"pages\":%d,"
				"\"busy\":%s,\"installedOnly\":%s,\"state\":",
				server->device.has_stick ? "true" : "false",
				launcher.open ? "true" : "false",
				launcher.games ? "true" : "false", launcher.page,
				launcher.focus, launcher.count, launcher.total,
				launcher.pages,
				settings.open ? "true" : "false", settings.focus,
				settings.count,
				apps.open ? "true" : "false", apps.focus, apps.count,
				apps.page, apps.pages, apps.busy ? "true" : "false",
				apps.installed_only ? "true" : "false") ||
			!kx_buf_add_json_string(&json, apps.state) ||
			!kx_buf_addf(&json, ",\"message\":") ||
			!kx_buf_add_json_string(&json, apps.message) ||
			!kx_buf_addf(&json,
				"},\"services\":{\"open\":%s,\"focus\":%d,"
				"\"count\":%d,\"page\":%d,\"pages\":%d,"
				"\"busy\":%s,\"id\":",
				services.open ? "true" : "false", services.focus,
				services.count, services.page, services.pages,
				services.busy ? "true" : "false") ||
			!kx_buf_add_json_string(&json, services.id) ||
			!kx_buf_addf(&json,
				",\"active\":%s,\"enabled\":%s,\"installed\":%s,"
				"\"message\":",
				services.active ? "true" : "false",
				services.enabled ? "true" : "false",
				services.installed ? "true" : "false") ||
			!kx_buf_add_json_string(&json, services.message) ||
			!kx_buf_addf(&json,
				"},\"power\":{\"battery\":%s,\"capacity\":%d,"
				"\"batteryState\":\"%s\",\"acOnline\":%s,"
				"\"lidClosed\":%s,\"secondsLeft\":%d,"
				"\"open\":%s,\"focus\":%d,\"count\":%d,"
				"\"lastAction\":\"%s\"},"
				"\"ime\":{\"manager\":%s,\"method\":%s,"
				"\"active\":%s,\"textInputs\":%d,"
				"\"popups\":%d},"
				"\"game\":{\"active\":%s,"
				"\"title\":",
				power.battery_present ? "true" : "false",
				power.capacity,
				kx_power_battery_name(power.battery_state),
				power.ac_online ? "true" : "false",
				power.lid_closed ? "true" : "false",
				power.seconds_left,
				power_ui.open ? "true" : "false", power_ui.focus,
				power_ui.count, kx_power_last_action(server->power),
				ime.manager ? "true" : "false",
				ime.method ? "true" : "false",
				ime.active ? "true" : "false",
				ime.text_inputs, ime.popups,
				server->game_mode ? "true" : "false") ||
			!kx_buf_add_json_string(&json, server->game_view != NULL
				? kx_view_title(server->game_view) : "") ||
			!kx_buf_addf(&json, "},\"active\":%d,\"tabs\":[",
				server->active != NULL
					? kx_layout_tab_index(server, server->active)
					: -1)) {
		goto fail;
	}

	bool first = true;
	struct kx_view *view;
	wl_list_for_each(view, &server->views, link) {
		if (!kx_buf_add(&json, first ? "{\"title\":" : ",{\"title\":")) {
			goto fail;
		}
		first = false;
		if (!kx_buf_add_json_string(&json, kx_view_title(view)) ||
				!kx_buf_addf(&json,
					",\"zoom\":\"%s\",\"fullscreen\":%s",
					scale_name(view->scale_mode),
					view->fullscreen ? "true" : "false")) {
			goto fail;
		}
		if (view == server->active &&
				!kx_buf_add(&json, ",\"active\":true")) {
			goto fail;
		}
		if (!kx_buf_add_char(&json, '}')) {
			goto fail;
		}
	}

	if (!kx_buf_add(&json, "],\"outputs\":[")) {
		goto fail;
	}
	bool first_output = true;
	int output_index = 0;
	struct kx_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		int active = output->active != NULL
			? kx_output_view_index(output, output->active) : -1;
		bool game = server->game_view != NULL &&
			server->game_view->output == output;
		if (!kx_buf_addf(&json,
				"%s{\"index\":%d,\"width\":%d,\"height\":%d,"
				"\"primary\":%s,\"views\":%d,\"active\":%d,"
				"\"game\":%s}",
				first_output ? "" : ",", output_index++,
				output->width, output->height,
				output->primary ? "true" : "false",
				output->view_count, active,
				game ? "true" : "false")) {
			goto fail;
		}
		first_output = false;
	}
	if (!kx_buf_add(&json, "]}")) {
		goto fail;
	}
	return kx_buf_take(&json);

fail:
	kx_buf_free(&json);
	return NULL;
}

