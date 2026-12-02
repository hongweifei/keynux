#include "keynux/core.h"
#include "keynux/app.h"

#include <getopt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <wlr/util/log.h>

static struct kx_server *running_server;

static int handle_term_signal(int signal, void *data) {
	(void)signal;
	(void)data;
	if (running_server != NULL) {
		kx_server_terminate(running_server);
	}
	return 0;
}

static void ensure_runtime_dir(void) {
	if (getenv("XDG_RUNTIME_DIR") != NULL) {
		return;
	}
	char path[64];
	snprintf(path, sizeof(path), "/run/user/%d", (int)getuid());
	setenv("XDG_RUNTIME_DIR", path, 1);
}

int main(int argc, char **argv) {
	const char *config_path = "/etc/keynux/keynux.conf";
	enum wlr_log_importance verbosity = WLR_INFO;
	bool headless = false;
	bool nested = false;

	int opt;
	while ((opt = getopt(argc, argv, "c:dhHvW")) != -1) {
		switch (opt) {
		case 'c':
			config_path = optarg;
			break;
		case 'd':
			verbosity = WLR_DEBUG;
			break;
		case 'H':
			headless = true;
			setenv("WLR_BACKENDS", "headless", 1);
			if (getenv("WLR_RENDERER") == NULL) {
				setenv("WLR_RENDERER", "pixman", 1);
			}
			break;
		case 'W':
			nested = true;
			setenv("WLR_BACKENDS", "wayland", 1);
			break;
		case 'h':
			printf("用法: keynux-wm [-c 配置文件] [-d] [-H] [-W] [-v]\n"
				"  -H  无头后端，用于无显示设备的环境\n"
				"  -W  嵌套运行于现有 Wayland 会话，用于桌面预览\n");
			return 0;
		case 'v':
			printf("keynux-wm %s\n", KEYNUX_VERSION);
			return 0;
		default:
			fprintf(stderr, "用法: keynux-wm [-c 配置文件] [-d]\n");
			return 1;
		}
	}

	wlr_log_init(verbosity, NULL);
	ensure_runtime_dir();

	setenv("XDG_CURRENT_DESKTOP", "Keynux", 1);
	setenv("XDG_SESSION_DESKTOP", "keynux", 1);
	setenv("XDG_SESSION_TYPE", "wayland", 1);
	setenv("XDG_MENU_PREFIX", "keynux-", 0);

	struct kx_server *server = kx_server_create(config_path, headless, nested);
	if (server == NULL) {
		return 1;
	}
	running_server = server;

	struct wl_event_loop *loop = wl_display_get_event_loop(server->display);
	wl_event_loop_add_signal(loop, SIGINT, handle_term_signal, NULL);
	wl_event_loop_add_signal(loop, SIGTERM, handle_term_signal, NULL);

	return kx_server_run(server) ? 0 : 1;
}
