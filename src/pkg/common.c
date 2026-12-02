#include "pkg_protocol.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

bool kx_pkg_name_valid(const char *name) {
	if (name == NULL || *name == '\0') {
		return false;
	}
	size_t length = strlen(name);
	if (length > 63) {
		return false;
	}
	if (!isalnum((unsigned char)name[0]) && name[0] != '@' &&
			name[0] != '_') {
		return false;
	}
	for (size_t i = 0; i < length; i++) {
		unsigned char c = (unsigned char)name[i];
		if (!isalnum(c) && c != '@' && c != '.' && c != '_' &&
				c != '+' && c != '-') {
			return false;
		}
	}
	return true;
}

int kx_pkg_connect(const char *path) {
	if (path == NULL || *path == '\0') {
		errno = EINVAL;
		return -1;
	}
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0) {
		return -1;
	}
	struct sockaddr_un address = {0};
	address.sun_family = AF_UNIX;
	if (strlen(path) >= sizeof(address.sun_path)) {
		close(fd);
		errno = ENAMETOOLONG;
		return -1;
	}
	snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
		int saved = errno;
		close(fd);
		errno = saved;
		return -1;
	}
	return fd;
}

static bool write_all(int fd, const char *data, size_t length) {
	size_t written = 0;
	while (written < length) {
		ssize_t chunk = write(fd, data + written, length - written);
		if (chunk < 0) {
			if (errno == EINTR) {
				continue;
			}
			return false;
		}
		if (chunk == 0) {
			return false;
		}
		written += (size_t)chunk;
	}
	return true;
}

char *kx_pkg_request(const char *path, const char *request) {
	int fd = kx_pkg_connect(path);
	if (fd < 0) {
		return NULL;
	}
	size_t request_length = strlen(request);
	bool sent = write_all(fd, request, request_length) &&
		write_all(fd, "\n", 1);
	if (sent) {
		shutdown(fd, SHUT_WR);
	}
	if (!sent) {
		close(fd);
		return NULL;
	}

	size_t capacity = 1024;
	size_t length = 0;
	char *response = malloc(capacity);
	if (response == NULL) {
		close(fd);
		return NULL;
	}
	for (;;) {
		if (length + 1 >= capacity) {
			size_t next = capacity * 2;
			char *grown = realloc(response, next);
			if (grown == NULL) {
				free(response);
				close(fd);
				return NULL;
			}
			response = grown;
			capacity = next;
		}
		ssize_t chunk = read(fd, response + length, capacity - length - 1);
		if (chunk < 0) {
			if (errno == EINTR) {
				continue;
			}
			free(response);
			close(fd);
			return NULL;
		}
		if (chunk == 0) {
			break;
		}
		length += (size_t)chunk;
		if (length > 1024 * 1024) {
			free(response);
			close(fd);
			errno = EFBIG;
			return NULL;
		}
	}
	close(fd);
	response[length] = '\0';
	return response;
}

static void trim(char *text) {
	char *start = text;
	while (*start != '\0' && isspace((unsigned char)*start)) {
		start++;
	}
	if (start != text) {
		memmove(text, start, strlen(start) + 1);
	}
	size_t length = strlen(text);
	while (length > 0 && isspace((unsigned char)text[length - 1])) {
		text[--length] = '\0';
	}
}

void kx_pkg_clean_field(char *text) {
	if (text == NULL) {
		return;
	}
	for (char *cursor = text; *cursor != '\0'; cursor++) {
		if (*cursor == '\t' || *cursor == '\r' || *cursor == '\n') {
			*cursor = ' ';
		}
	}
	trim(text);
}

static void parse_catalog_file(const char *path, const char *fallback_id,
		struct kx_pkg_catalog_entry *entry) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return;
	}
	snprintf(entry->id, sizeof(entry->id), "%s", fallback_id);
	entry->order = 1000;
	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		trim(line);
		if (line[0] == '\0' || line[0] == '#') {
			continue;
		}
		char *equals = strchr(line, '=');
		if (equals == NULL) {
			continue;
		}
		*equals = '\0';
		char *key = line;
		char *value = equals + 1;
		trim(key);
		trim(value);
		if (strcmp(key, "id") == 0) {
			snprintf(entry->id, sizeof(entry->id), "%s", value);
		} else if (strcmp(key, "name") == 0) {
			snprintf(entry->name, sizeof(entry->name), "%s", value);
		} else if (strcmp(key, "package") == 0) {
			snprintf(entry->package, sizeof(entry->package), "%s", value);
		} else if (strcmp(key, "requires") == 0) {
			snprintf(entry->requires, sizeof(entry->requires), "%s", value);
		} else if (strcmp(key, "comment") == 0) {
			snprintf(entry->comment, sizeof(entry->comment), "%s", value);
		} else if (strcmp(key, "category") == 0) {
			snprintf(entry->category, sizeof(entry->category), "%s", value);
		} else if (strcmp(key, "order") == 0) {
			entry->order = atoi(value);
		}
	}
	fclose(file);
	kx_pkg_clean_field(entry->id);
	kx_pkg_clean_field(entry->name);
	kx_pkg_clean_field(entry->package);
	kx_pkg_clean_field(entry->requires);
	kx_pkg_clean_field(entry->comment);
	kx_pkg_clean_field(entry->category);
}

static int category_rank(const char *category) {
	static const char *const order[] = {
		"增强", "网络", "影音", "图形", "办公", "工具",
		"游戏", "开发", "系统", "其他",
	};
	for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
		if (strcmp(category, order[i]) == 0) {
			return (int)i;
		}
	}
	return (int)(sizeof(order) / sizeof(order[0]));
}

static int compare_entries(const void *left, const void *right) {
	const struct kx_pkg_catalog_entry *a = left;
	const struct kx_pkg_catalog_entry *b = right;
	int category = category_rank(a->category) - category_rank(b->category);
	if (category != 0) {
		return category;
	}
	if (a->order != b->order) {
		return a->order - b->order;
	}
	return strcmp(a->name, b->name);
}

int kx_pkg_load_catalog(const char *directory,
		struct kx_pkg_catalog_entry *entries, int capacity) {
	if (directory == NULL || entries == NULL || capacity <= 0) {
		return 0;
	}
	DIR *dir = opendir(directory);
	if (dir == NULL) {
		return 0;
	}
	int count = 0;
	struct dirent *item;
	while ((item = readdir(dir)) != NULL && count < capacity) {
		size_t length = strlen(item->d_name);
		if (length < 5 ||
				strcmp(item->d_name + length - 4, ".app") != 0) {
			continue;
		}
		char path[512];
		snprintf(path, sizeof(path), "%s/%s", directory, item->d_name);
		char fallback[32];
		snprintf(fallback, sizeof(fallback), "%.*s",
			(int)(length - 4), item->d_name);
		struct kx_pkg_catalog_entry entry = {0};
		parse_catalog_file(path, fallback, &entry);
		if (entry.name[0] == '\0' || !kx_pkg_name_valid(entry.package)) {
			continue;
		}
		if (entry.id[0] == '\0') {
			snprintf(entry.id, sizeof(entry.id), "%s", fallback);
		}
		if (entry.category[0] == '\0') {
			snprintf(entry.category, sizeof(entry.category), "其他");
		}
		entries[count++] = entry;
	}
	closedir(dir);
	qsort(entries, (size_t)count, sizeof(entries[0]), compare_entries);
	return count;
}
