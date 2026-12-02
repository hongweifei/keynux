/* 会话命令分发：把行式 JSON 命令映射到合成器与界面接口。 */
#include "ipc/ipc_internal.h"

#include "keynux/app.h"
#include "keynux/core.h"
#include "keynux/focus.h"
#include "keynux/game.h"
#include "keynux/input.h"
#include "keynux/ipc.h"
#include "keynux/layout.h"
#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/snapshot.h"
#include "keynux/text_input.h"
#include "keynux/ui.h"
#include "keynux/view.h"

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>

static bool ui_button_from_name(const char *name, enum kx_btn *button) {
	static const struct {
		const char *name;
		enum kx_btn button;
	} map[] = {
		{"a", KX_BTN_A}, {"b", KX_BTN_B}, {"x", KX_BTN_X},
		{"y", KX_BTN_Y}, {"up", KX_BTN_UP}, {"down", KX_BTN_DOWN},
		{"left", KX_BTN_LEFT}, {"right", KX_BTN_RIGHT},
		{"l1", KX_BTN_L1}, {"r1", KX_BTN_R1},
	};
	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
		if (strcmp(name, map[i].name) == 0) {
			*button = map[i].button;
			return true;
		}
	}
	return false;
}

char *kx_ipc_command_execute(struct kx_server *server, const char *request) {
	char command[64] = "";
	kx_ipc_request_string(request, "cmd", command, sizeof(command));

	char *response = NULL;

	if (strcmp(command, "state") == 0) {
		return kx_ipc_state_build(server);
	} else if (strcmp(command, "tab.next") == 0) {
		kx_layout_focus_next(server, 1);
	} else if (strcmp(command, "tab.prev") == 0) {
		kx_layout_focus_next(server, -1);
	} else if (strcmp(command, "tab.close") == 0) {
		kx_layout_close_active(server);
	} else if (strcmp(command, "tab.activate") == 0) {
		kx_layout_focus_index(server, kx_ipc_request_int(request, "index", 0));
	} else if (strcmp(command, "launcher.toggle") == 0) {
		kx_ui_launcher_toggle(server);
	} else if (strcmp(command, "launcher.games") == 0) {
		kx_ui_launcher_show(server, true);
	} else if (strcmp(command, "launcher.apps") == 0) {
		kx_ui_launcher_show(server, false);
	} else if (strcmp(command, "launcher.reload") == 0) {
		kx_ui_launcher_reload(server);
	} else if (strcmp(command, "settings.open") == 0) {
		kx_ui_settings_show(server, true);
	} else if (strcmp(command, "settings.close") == 0) {
		kx_ui_settings_show(server, false);
	} else if (strcmp(command, "apps.open") == 0) {
		kx_ui_appmgr_show(server, true, false);
	} else if (strcmp(command, "apps.close") == 0) {
		kx_ui_appmgr_show(server, false, false);
	} else if (strcmp(command, "apps.reload") == 0) {
		kx_ui_appmgr_reload(server);
	} else if (strcmp(command, "apps.install") == 0 ||
			strcmp(command, "apps.remove") == 0) {
		char package[64] = "";
		if (!kx_ipc_request_string(request, "package", package,
				sizeof(package)) ||
				!kx_ui_appmgr_action(server, package,
					strcmp(command, "apps.remove") == 0)) {
			response = strdup("{\"ok\":false,\"error\":\"包名不合法\"}");
			return response;
		}
	} else if (strcmp(command, "apps.state") == 0) {
		return kx_ipc_state_build(server);
	} else if (strcmp(command, "services.open") == 0) {
		kx_ui_services_show(server, true, false);
	} else if (strcmp(command, "services.close") == 0) {
		kx_ui_services_show(server, false, false);
	} else if (strcmp(command, "services.reload") == 0) {
		kx_ui_services_reload(server);
	} else if (strcmp(command, "services.start") == 0 ||
			strcmp(command, "services.stop") == 0 ||
			strcmp(command, "services.enable") == 0 ||
			strcmp(command, "services.disable") == 0) {
		char service[16] = "";
		enum kx_service_action action = strcmp(command,
			"services.start") == 0 ? KX_SERVICE_START :
			strcmp(command, "services.stop") == 0 ? KX_SERVICE_STOP :
			strcmp(command, "services.enable") == 0
				? KX_SERVICE_ENABLE : KX_SERVICE_DISABLE;
		if (!kx_ipc_request_string(request, "id", service,
				sizeof(service)) ||
				!kx_ui_services_action(server, service, action)) {
			response = strdup("{\"ok\":false,\"error\":\"服务不可用\"}");
			return response;
		}
	} else if (strcmp(command, "services.state") == 0) {
		return kx_ipc_state_build(server);
	} else if (strcmp(command, "power.open") == 0) {
		kx_ui_power_show(server, true);
	} else if (strcmp(command, "power.close") == 0) {
		kx_ui_power_show(server, false);
	} else if (strcmp(command, "power.toggle") == 0) {
		kx_ui_power_toggle(server);
	} else if (strcmp(command, "power.suspend") == 0) {
		if (!kx_power_action(server, KX_POWER_SUSPEND)) {
			response = strdup("{\"ok\":false,\"error\":\"电源模块不可用\"}");
			return response;
		}
	} else if (strcmp(command, "power.reboot") == 0) {
		if (!kx_power_action(server, KX_POWER_REBOOT)) {
			response = strdup("{\"ok\":false,\"error\":\"电源模块不可用\"}");
			return response;
		}
	} else if (strcmp(command, "power.off") == 0) {
		if (!kx_power_action(server, KX_POWER_OFF)) {
			response = strdup("{\"ok\":false,\"error\":\"电源模块不可用\"}");
			return response;
		}
	} else if (strcmp(command, "power.refresh") == 0) {
		kx_power_poll(server->power);
	} else if (strcmp(command, "power.status") == 0) {
		return kx_ipc_state_build(server);
	} else if (strcmp(command, "ui.key") == 0) {
		char name[32] = "";
		enum kx_btn button;
		if (kx_ipc_request_string(request, "key", name, sizeof(name)) &&
				ui_button_from_name(name, &button)) {
			kx_ui_handle_button(server, button, true);
		} else {
			response = strdup("{\"ok\":false,\"error\":\"unknown key\"}");
			return response;
		}
	} else if (strcmp(command, "kb.toggle") == 0) {
		kx_input_toggle_osk(server->input);
	} else if (strcmp(command, "kb.hide") == 0) {
		kx_input_hide_osk(server->input);
	} else if (strcmp(command, "pointer.on") == 0) {
		kx_input_set_pointer_mode(server->input, true);
	} else if (strcmp(command, "pointer.off") == 0) {
		kx_input_set_pointer_mode(server->input, false);
	} else if (strcmp(command, "game.enter") == 0) {
		if (server->active == NULL) {
			return strdup("{\"ok\":false,\"error\":\"当前没有活动窗口\"}");
		}
		kx_game_enter(server, server->active);
	} else if (strcmp(command, "game.exit") == 0) {
		kx_game_exit(server);
	} else if (strcmp(command, "game.toggle") == 0) {
		if (server->game_mode) {
			kx_game_exit(server);
		} else if (server->active != NULL) {
			kx_game_enter(server, server->active);
		} else {
			return strdup("{\"ok\":false,\"error\":\"当前没有活动窗口\"}");
		}
	} else if (strcmp(command, "zoom.toggle") == 0) {
		if (server->active != NULL) {
			kx_view_toggle_zoom(server->active);
		}
	} else if (strcmp(command, "zoom.set") == 0) {
		char mode[32] = "";
		kx_ipc_request_string(request, "mode", mode, sizeof(mode));
		enum kx_scale_mode target = KX_SCALE_NATIVE;
		if (strcmp(mode, "fit") == 0) {
			target = KX_SCALE_FIT;
		} else if (strcmp(mode, "stretch") == 0) {
			target = KX_SCALE_STRETCH;
		}
		if (server->active != NULL) {
			kx_view_set_scale_mode(server->active, target);
		}
	} else if (strcmp(command, "layout.set") == 0) {
		char mode[32] = "";
		kx_ipc_request_string(request, "mode", mode, sizeof(mode));
		kx_layout_set_mode(server, strcmp(mode, "kiosk") == 0
			? KX_LAYOUT_KIOSK : KX_LAYOUT_TABBED);
	} else if (strcmp(command, "view.launch") == 0) {
		char line[512] = "";
		if (kx_ipc_request_string(request, "exec", line, sizeof(line))) {
			kx_spawn(line);
		}
	} else if (strcmp(command, "output.focus") == 0) {
		int index = kx_ipc_request_int(request, "index", 0);
		struct kx_output *output;
		int current = 0;
		wl_list_for_each(output, &server->outputs, link) {
			if (current == index) {
				kx_server_focus_output(server, output);
				break;
			}
			current++;
		}
	} else if (strcmp(command, "screenshot.output") == 0) {
		char path[PATH_MAX] = "";
		int index = kx_ipc_request_int(request, "index", 0);
		if (kx_ipc_request_string(request, "path", path, sizeof(path))) {
			struct kx_output *output;
			int current = 0;
			bool done = false;
			kx_ui_flush(server);
			wl_list_for_each(output, &server->outputs, link) {
				if (current == index) {
					done = kx_server_screenshot_output(server, output, path);
					break;
				}
				current++;
			}
			if (!done) {
				response = strdup("{\"ok\":false,\"error\":\"screenshot failed\"}");
				return response;
			}
		}
	} else if (strcmp(command, "screenshot") == 0) {
		char path[PATH_MAX] = "";
		if (kx_ipc_request_string(request, "path", path, sizeof(path))) {
			kx_ui_flush(server);
			if (!kx_server_screenshot(server, path)) {
				response = strdup("{\"ok\":false,\"error\":\"screenshot failed\"}");
				return response;
			}
		}
	} else if (strcmp(command, "session.quit") == 0) {
		kx_server_terminate(server);
	} else {
		response = strdup("{\"ok\":false,\"error\":\"unknown command\"}");
		return response;
	}

	if (response == NULL) {
		response = kx_ipc_state_build(server);
	}
	if (response == NULL) {
		response = strdup("{\"ok\":false,\"error\":\"out of memory\"}");
	}
	return response;
}

