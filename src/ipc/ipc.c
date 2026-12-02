#include "keynux/core.h"
#include "keynux/app.h"
#include "keynux/focus.h"
#include "keynux/layout.h"
#include "keynux/snapshot.h"

#include "keynux/game.h"
#include "keynux/input.h"
#include "keynux/ipc.h"
#include "keynux/output.h"
#include "keynux/power.h"
#include "keynux/text_input.h"
#include "keynux/view.h"
#include "keynux/ui.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/util/log.h>

struct kx_ipc_client {
	struct kx_ipc *ipc;
	int fd;
	struct wl_event_source *source;
	size_t length;
	char buffer[8192];
};

struct kx_ipc {
	struct kx_server *server;
	int fd;
	char path[512];
	struct wl_event_source *source;
	struct wl_list clients;
};

static bool json_get_string(const char *json, const char *key, char *out,
		size_t size) {
	char pattern[64];
	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	const char *found = strstr(json, pattern);
	if (found == NULL) {
		return false;
	}
	const char *colon = strchr(found + strlen(pattern), ':');
	if (colon == NULL) {
		return false;
	}
	const char *quote = strchr(colon, '"');
	if (quote == NULL) {
		return false;
	}
	quote++;
	size_t written = 0;
	while (*quote != '\0' && *quote != '"' && written + 1 < size) {
		if (*quote == '\\' && quote[1] != '\0') {
			quote++;
		}
		out[written++] = *quote++;
	}
	out[written] = '\0';
	return true;
}

static int json_get_int(const char *json, const char *key, int fallback) {
	char pattern[64];
	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	const char *found = strstr(json, pattern);
	if (found == NULL) {
		return fallback;
	}
	const char *colon = strchr(found + strlen(pattern), ':');
	if (colon == NULL) {
		return fallback;
	}
	return atoi(colon + 1);
}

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

struct kx_json {
	char *data;
	size_t length;
	size_t capacity;
};

static void json_destroy(struct kx_json *json) {
	free(json->data);
	json->data = NULL;
	json->length = 0;
	json->capacity = 0;
}

static bool json_reserve(struct kx_json *json, size_t extra) {
	if (extra > SIZE_MAX - json->length - 1) {
		return false;
	}
	size_t needed = json->length + extra + 1;
	if (needed <= json->capacity) {
		return true;
	}
	size_t capacity = json->capacity == 0 ? 512 : json->capacity;
	while (capacity < needed) {
		if (capacity > SIZE_MAX / 2) {
			capacity = needed;
			break;
		}
		capacity *= 2;
	}
	char *data = realloc(json->data, capacity);
	if (data == NULL) {
		return false;
	}
	json->data = data;
	json->capacity = capacity;
	return true;
}

static bool json_append_raw(struct kx_json *json, const char *text,
		size_t length) {
	if (!json_reserve(json, length)) {
		return false;
	}
	memcpy(json->data + json->length, text, length);
	json->length += length;
	json->data[json->length] = '\0';
	return true;
}

static bool json_append(struct kx_json *json, const char *text) {
	return json_append_raw(json, text, strlen(text));
}

static bool json_append_char(struct kx_json *json, char value) {
	return json_append_raw(json, &value, 1);
}

static bool json_appendf(struct kx_json *json, const char *format, ...) {
	va_list args;
	va_list copy;
	va_start(args, format);
	va_copy(copy, args);
	int needed = vsnprintf(NULL, 0, format, args);
	va_end(args);
	if (needed < 0) {
		va_end(copy);
		return false;
	}
	if (!json_reserve(json, (size_t)needed)) {
		va_end(copy);
		return false;
	}
	vsnprintf(json->data + json->length,
		json->capacity - json->length, format, copy);
	va_end(copy);
	json->length += (size_t)needed;
	return true;
}

static bool json_append_string(struct kx_json *json, const char *text) {
	if (!json_append_char(json, '"')) {
		return false;
	}
	if (text != NULL) {
		for (const unsigned char *cursor = (const unsigned char *)text;
				*cursor != '\0'; cursor++) {
			const char *escape = NULL;
			char unicode[7];
			switch (*cursor) {
			case '"': escape = "\\\""; break;
			case '\\': escape = "\\\\"; break;
			case '\b': escape = "\\b"; break;
			case '\f': escape = "\\f"; break;
			case '\n': escape = "\\n"; break;
			case '\r': escape = "\\r"; break;
			case '\t': escape = "\\t"; break;
			default:
				if (*cursor < 0x20) {
					snprintf(unicode, sizeof(unicode), "\\u%04x",
						*cursor);
					escape = unicode;
				}
				break;
			}
			if (escape != NULL) {
				if (!json_append(json, escape)) {
					return false;
				}
			} else if (!json_append_char(json, (char)*cursor)) {
				return false;
			}
		}
	}
	return json_append_char(json, '"');
}

static char *build_state(struct kx_server *server) {
	struct kx_json json = {0};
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

	if (!json_appendf(&json,
			"{\"ok\":true,\"views\":%d,\"layout\":\"%s\","
			"\"tabBar\":true,\"osk\":%s,\"pointer\":%s,"
			"\"cursorX\":%.1f,\"cursorY\":%.1f,"
			"\"device\":{\"id\":",
			server->view_count, layout_name(server->layout_mode),
			server->osk_visible ? "true" : "false",
			kx_input_pointer_mode(server->input) ? "true" : "false",
			server->cursor->x, server->cursor->y) ||
			!json_append_string(&json, server->device.id) ||
			!json_appendf(&json, ",\"name\":") ||
			!json_append_string(&json, server->device.name) ||
			!json_appendf(&json,
				",\"width\":%d,\"height\":%d,\"panel\":",
				server->device.width, server->device.height) ||
			!json_append_string(&json, server->device.panel) ||
			!json_appendf(&json, ",\"stick\":%s},"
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
			!json_append_string(&json, apps.state) ||
			!json_appendf(&json, ",\"message\":") ||
			!json_append_string(&json, apps.message) ||
			!json_appendf(&json,
				"},\"services\":{\"open\":%s,\"focus\":%d,"
				"\"count\":%d,\"page\":%d,\"pages\":%d,"
				"\"busy\":%s,\"id\":",
				services.open ? "true" : "false", services.focus,
				services.count, services.page, services.pages,
				services.busy ? "true" : "false") ||
			!json_append_string(&json, services.id) ||
			!json_appendf(&json,
				",\"active\":%s,\"enabled\":%s,\"installed\":%s,"
				"\"message\":",
				services.active ? "true" : "false",
				services.enabled ? "true" : "false",
				services.installed ? "true" : "false") ||
			!json_append_string(&json, services.message) ||
			!json_appendf(&json,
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
			!json_append_string(&json, server->game_view != NULL
				? kx_view_title(server->game_view) : "") ||
			!json_appendf(&json, "},\"active\":%d,\"tabs\":[",
				server->active != NULL
					? kx_layout_tab_index(server, server->active)
					: -1)) {
		goto fail;
	}

	bool first = true;
	struct kx_view *view;
	wl_list_for_each(view, &server->views, link) {
		if (!json_append(&json, first ? "{\"title\":" : ",{\"title\":")) {
			goto fail;
		}
		first = false;
		if (!json_append_string(&json, kx_view_title(view)) ||
				!json_appendf(&json,
					",\"zoom\":\"%s\",\"fullscreen\":%s",
					scale_name(view->scale_mode),
					view->fullscreen ? "true" : "false")) {
			goto fail;
		}
		if (view == server->active &&
				!json_append(&json, ",\"active\":true")) {
			goto fail;
		}
		if (!json_append_char(&json, '}')) {
			goto fail;
		}
	}

	if (!json_append(&json, "],\"outputs\":[")) {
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
		if (!json_appendf(&json,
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
	if (!json_append(&json, "]}")) {
		goto fail;
	}
	return json.data;

fail:
	json_destroy(&json);
	return NULL;
}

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

char *kx_ipc_dispatch(struct kx_server *server, const char *request) {
	char command[64] = "";
	json_get_string(request, "cmd", command, sizeof(command));

	char *response = NULL;

	if (strcmp(command, "state") == 0) {
		return build_state(server);
	} else if (strcmp(command, "tab.next") == 0) {
		kx_layout_focus_next(server, 1);
	} else if (strcmp(command, "tab.prev") == 0) {
		kx_layout_focus_next(server, -1);
	} else if (strcmp(command, "tab.close") == 0) {
		kx_layout_close_active(server);
	} else if (strcmp(command, "tab.activate") == 0) {
		kx_layout_focus_index(server, json_get_int(request, "index", 0));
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
		if (!json_get_string(request, "package", package,
				sizeof(package)) ||
				!kx_ui_appmgr_action(server, package,
					strcmp(command, "apps.remove") == 0)) {
			response = strdup("{\"ok\":false,\"error\":\"包名不合法\"}");
			return response;
		}
	} else if (strcmp(command, "apps.state") == 0) {
		return build_state(server);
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
		if (!json_get_string(request, "id", service,
				sizeof(service)) ||
				!kx_ui_services_action(server, service, action)) {
			response = strdup("{\"ok\":false,\"error\":\"服务不可用\"}");
			return response;
		}
	} else if (strcmp(command, "services.state") == 0) {
		return build_state(server);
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
		return build_state(server);
	} else if (strcmp(command, "ui.key") == 0) {
		char name[32] = "";
		enum kx_btn button;
		if (json_get_string(request, "key", name, sizeof(name)) &&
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
		json_get_string(request, "mode", mode, sizeof(mode));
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
		json_get_string(request, "mode", mode, sizeof(mode));
		kx_layout_set_mode(server, strcmp(mode, "kiosk") == 0
			? KX_LAYOUT_KIOSK : KX_LAYOUT_TABBED);
	} else if (strcmp(command, "view.launch") == 0) {
		char line[512] = "";
		if (json_get_string(request, "exec", line, sizeof(line))) {
			kx_spawn(line);
		}
	} else if (strcmp(command, "output.focus") == 0) {
		int index = json_get_int(request, "index", 0);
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
		int index = json_get_int(request, "index", 0);
		if (json_get_string(request, "path", path, sizeof(path))) {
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
		if (json_get_string(request, "path", path, sizeof(path))) {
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
		response = build_state(server);
	}
	if (response == NULL) {
		response = strdup("{\"ok\":false,\"error\":\"out of memory\"}");
	}
	return response;
}

static void client_close(struct kx_ipc_client *client) {
	wl_event_source_remove(client->source);
	close(client->fd);
	free(client);
}

static int handle_client_readable(int fd, uint32_t mask, void *data) {
	struct kx_ipc_client *client = data;

	if (client->length + 1 >= sizeof(client->buffer)) {
		static const char reply[] =
			"{\"ok\":false,\"error\":\"request too large\"}\n";
		write(fd, reply, sizeof(reply) - 1);
		client_close(client);
		return 0;
	}

	ssize_t count = read(fd, client->buffer + client->length,
		sizeof(client->buffer) - client->length - 1);
	if (count <= 0) {
		client_close(client);
		return 0;
	}
	client->length += (size_t)count;
	client->buffer[client->length] = '\0';

	char *newline = strchr(client->buffer, '\n');
	if (newline == NULL) {
		return 0;
	}
	*newline = '\0';

	char *response = kx_ipc_dispatch(client->ipc->server, client->buffer);
	if (response != NULL) {
		size_t length = strlen(response);
		size_t written = 0;
		while (written < length) {
			ssize_t chunk = write(fd, response + written, length - written);
			if (chunk <= 0) {
				break;
			}
			written += (size_t)chunk;
		}
		write(fd, "\n", 1);
		free(response);
	}
	client_close(client);
	return 0;
}

static int handle_accept(int fd, uint32_t mask, void *data) {
	struct kx_ipc *ipc = data;

	int client_fd = accept4(fd, NULL, NULL, SOCK_CLOEXEC);
	if (client_fd < 0) {
		return 0;
	}

	struct kx_ipc_client *client = calloc(1, sizeof(*client));
	if (client == NULL) {
		close(client_fd);
		return 0;
	}
	client->ipc = ipc;
	client->fd = client_fd;

	struct wl_event_loop *loop = wl_display_get_event_loop(ipc->server->display);
	client->source = wl_event_loop_add_fd(loop, client_fd, WL_EVENT_READABLE,
		handle_client_readable, client);
	if (client->source == NULL) {
		close(client_fd);
		free(client);
	}
	return 0;
}

struct kx_ipc *kx_ipc_create(struct kx_server *server) {
	struct kx_ipc *ipc = calloc(1, sizeof(*ipc));
	ipc->server = server;

	const char *runtime = getenv("XDG_RUNTIME_DIR");
	const char *display = getenv("WAYLAND_DISPLAY");
	snprintf(ipc->path, sizeof(ipc->path), "%s/keynux-%s.sock",
		runtime != NULL ? runtime : "/tmp",
		display != NULL ? display : "wayland-0");

	unlink(ipc->path);
	ipc->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (ipc->fd < 0) {
		wlr_log_errno(WLR_ERROR, "无法创建 IPC 套接字");
		free(ipc);
		return NULL;
	}

	struct sockaddr_un address;
	memset(&address, 0, sizeof(address));
	address.sun_family = AF_UNIX;
	size_t path_length = strlen(ipc->path);
	if (path_length >= sizeof(address.sun_path) - 1) {
		wlr_log(WLR_ERROR, "IPC 路径过长: %s", ipc->path);
		close(ipc->fd);
		free(ipc);
		return NULL;
	}
	memcpy(address.sun_path, ipc->path, path_length + 1);
	if (bind(ipc->fd, (struct sockaddr *)&address, sizeof(address)) != 0 ||
			listen(ipc->fd, 8) != 0) {
		wlr_log_errno(WLR_ERROR, "无法监听 IPC 套接字 %s", ipc->path);
		close(ipc->fd);
		free(ipc);
		return NULL;
	}
	chmod(ipc->path, 0600);

	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	ipc->source = wl_event_loop_add_fd(loop, ipc->fd, WL_EVENT_READABLE,
		handle_accept, ipc);
	wlr_log(WLR_INFO, "IPC 套接字 %s", ipc->path);
	return ipc;
}

void kx_ipc_destroy(struct kx_ipc *ipc) {
	if (ipc == NULL) {
		return;
	}
	unlink(ipc->path);
	close(ipc->fd);
	free(ipc);
}
