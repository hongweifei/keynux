/* IPC 传输层：Unix 域套接字、客户端生命周期与请求边界。 */
#include "keynux/core.h"
#include "keynux/ipc.h"

#include "ipc/ipc_internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <wayland-server-core.h>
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

char *kx_ipc_dispatch(struct kx_server *server, const char *request) {
	char *response = kx_ipc_command_execute(server, request);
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
