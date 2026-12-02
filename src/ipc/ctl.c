/* keynuxctl：向运行中的合成器发送一条控制指令 */
#include "util/buf.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static char *join_arguments(int argc, char **argv, int first) {
	struct kx_buf buf = {0};
	for (int i = first; i < argc; i++) {
		if (i > first && !kx_buf_add_char(&buf, ' ')) {
			kx_buf_free(&buf);
			return NULL;
		}
		if (!kx_buf_add(&buf, argv[i])) {
			kx_buf_free(&buf);
			return NULL;
		}
	}
	if (buf.length == 0) {
		return strdup("");
	}
	return kx_buf_take(&buf);
}

static const char *skip_index(const char *payload) {
	while (*payload != '\0' && isdigit((unsigned char)*payload)) {
		payload++;
	}
	while (isspace((unsigned char)*payload)) {
		payload++;
	}
	return payload;
}

static bool build_request(struct kx_buf *request, int argc, char **argv) {
	const char *command = argv[1];
	char *payload = join_arguments(argc, argv, 2);
	if (payload == NULL) {
		return false;
	}

	bool ok = kx_buf_add(request, "{\"cmd\":") &&
		kx_buf_add_json_string(request, command);
	if (!ok) {
		free(payload);
		return false;
	}

	if (strcmp(command, "tab.activate") == 0 ||
			strcmp(command, "output.focus") == 0) {
		ok = kx_buf_addf(request, ",\"index\":%d", atoi(payload));
	} else if (strcmp(command, "screenshot.output") == 0) {
		const char *path = skip_index(payload);
		if (*path == '\0') {
			fprintf(stderr, "screenshot.output 需要输出序号与文件路径\n");
			free(payload);
			return false;
		}
		ok = kx_buf_addf(request, ",\"index\":%d,\"path\":",
				atoi(payload)) &&
			kx_buf_add_json_string(request, path);
	} else if (strcmp(command, "ui.key") == 0) {
		ok = kx_buf_add(request, ",\"key\":") &&
			kx_buf_add_json_string(request, payload);
	} else if (strcmp(command, "screenshot") == 0) {
		ok = kx_buf_add(request, ",\"path\":") &&
			kx_buf_add_json_string(request, payload);
	} else if (strcmp(command, "apps.install") == 0 ||
			strcmp(command, "apps.remove") == 0) {
		ok = kx_buf_add(request, ",\"package\":") &&
			kx_buf_add_json_string(request, payload);
	} else if (strcmp(command, "services.start") == 0 ||
			strcmp(command, "services.stop") == 0 ||
			strcmp(command, "services.enable") == 0 ||
			strcmp(command, "services.disable") == 0) {
		ok = kx_buf_add(request, ",\"id\":") &&
			kx_buf_add_json_string(request, payload);
	} else if (payload[0] != '\0') {
		ok = kx_buf_add(request, ",\"exec\":") &&
			kx_buf_add_json_string(request, payload) &&
			kx_buf_add(request, ",\"mode\":") &&
			kx_buf_add_json_string(request, payload);
	}
	free(payload);
	return ok && kx_buf_add(request, "}\n");
}

static bool write_all(int fd, const char *data, size_t length) {
	size_t written = 0;
	while (written < length) {
		ssize_t count = write(fd, data + written, length - written);
		if (count < 0) {
			if (errno == EINTR) {
				continue;
			}
			return false;
		}
		written += (size_t)count;
	}
	return true;
}

static void usage(void) {
	fprintf(stderr,
		"用法: keynuxctl <命令> [参数]\n"
		"命令: state tab.next tab.prev tab.close tab.activate <序号>\n"
		"      launcher.toggle launcher.games launcher.apps launcher.reload\n"
		"      settings.open settings.close\n"
		"      apps.open apps.close apps.reload apps.state\n"
		"      apps.install <包名> apps.remove <包名>\n"
		"      services.open services.close services.reload services.state\n"
		"      services.start <编号> services.stop <编号>\n"
		"      services.enable <编号> services.disable <编号>\n"
		"      kb.toggle kb.hide\n"
		"      ui.key <left|right|up|down|a|b|x|y|l1|r1>\n"
		"      pointer.on pointer.off\n"
		"      game.enter game.exit game.toggle\n"
		"      zoom.toggle zoom.set <native|fit|stretch>\n"
		"      layout.set <tabbed|kiosk> view.launch <命令> screenshot <文件>\n"
		"      screenshot.output <输出序号> <文件> output.focus <输出序号>\n"
		"      session.quit\n");
}

int main(int argc, char **argv) {
	if (argc < 2) {
		usage();
		return 1;
	}

	char path[512];
	const char *override = getenv("KEYNUX_SOCKET");
	int path_length;
	if (override != NULL) {
		path_length = snprintf(path, sizeof(path), "%s", override);
	} else {
		const char *runtime = getenv("XDG_RUNTIME_DIR");
		const char *display = getenv("WAYLAND_DISPLAY");
		path_length = snprintf(path, sizeof(path), "%s/keynux-%s.sock",
			runtime != NULL ? runtime : "/tmp",
			display != NULL ? display : "wayland-0");
	}
	if (path_length < 0 || (size_t)path_length >= sizeof(path)) {
		fprintf(stderr, "套接字路径过长\n");
		return 1;
	}

	struct kx_buf request = {0};
	if (!build_request(&request, argc, argv)) {
		kx_buf_free(&request);
		return 1;
	}

	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("socket");
		kx_buf_free(&request);
		return 1;
	}

	struct sockaddr_un address = {0};
	address.sun_family = AF_UNIX;
	if (strlen(path) >= sizeof(address.sun_path)) {
		fprintf(stderr, "套接字路径过长：%s\n", path);
		close(fd);
		kx_buf_free(&request);
		return 1;
	}
	memcpy(address.sun_path, path, strlen(path) + 1);

	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
		fprintf(stderr, "无法连接 %s: %s\n", path, strerror(errno));
		close(fd);
		kx_buf_free(&request);
		return 1;
	}

	if (!write_all(fd, request.data, request.length)) {
		perror("write");
		close(fd);
		kx_buf_free(&request);
		return 1;
	}
	kx_buf_free(&request);
	shutdown(fd, SHUT_WR);

	char buffer[4096];
	ssize_t count;
	while ((count = read(fd, buffer, sizeof(buffer))) > 0) {
		fwrite(buffer, 1, (size_t)count, stdout);
	}
	close(fd);
	return 0;
}
