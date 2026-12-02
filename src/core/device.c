#include "keynux/device.h"

#include "keynux/core.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/util/log.h>

#define KX_DEVICE_MATCH_MAX 512
#define KX_DEVICE_IDENTITY_MAX 512

static char *trim(char *text) {
	while (*text == ' ' || *text == '\t') {
		text++;
	}
	char *end = text + strlen(text);
	while (end > text && (end[-1] == '\n' || end[-1] == '\r' ||
			end[-1] == ' ' || end[-1] == '\t')) {
		*--end = '\0';
	}
	return text;
}

static void copy_string(char *target, size_t size, const char *source) {
	if (size == 0) {
		return;
	}
	snprintf(target, size, "%s", source != NULL ? source : "");
}

static bool read_text_file(const char *path, char *output, size_t size) {
	if (path == NULL || output == NULL || size == 0) {
		return false;
	}
	FILE *file = fopen(path, "rb");
	if (file == NULL) {
		return false;
	}
	size_t length = fread(output, 1, size - 1, file);
	output[length] = '\0';
	fclose(file);
	for (size_t i = 0; i < length; i++) {
		if (output[i] == '\0') {
			output[i] = ' ';
		}
	}
	char *text = trim(output);
	if (text != output) {
		memmove(output, text, strlen(text) + 1);
	}
	return output[0] != '\0';
}

static bool read_profile_value(const char *path, const char *key,
		char *output, size_t size) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return false;
	}
	char line[512];
	bool found = false;
	while (fgets(line, sizeof(line), file) != NULL) {
		char *text = trim(line);
		if (*text == '\0' || *text == '#') {
			continue;
		}
		char *separator = strchr(text, '=');
		if (separator == NULL) {
			continue;
		}
		*separator = '\0';
		char *name = trim(text);
		if (strcmp(name, key) != 0) {
			continue;
		}
		copy_string(output, size, trim(separator + 1));
		found = true;
		break;
	}
	fclose(file);
	return found;
}

static bool load_profile(const char *path, struct kx_device *device,
		char *match, size_t match_size) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return false;
	}
	match[0] = '\0';
	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		char *text = trim(line);
		if (*text == '\0' || *text == '#') {
			continue;
		}
		char *separator = strchr(text, '=');
		if (separator == NULL) {
			continue;
		}
		*separator = '\0';
		char *key = trim(text);
		char *value = trim(separator + 1);
		if (strcmp(key, "id") == 0) {
			copy_string(device->id, sizeof(device->id), value);
		} else if (strcmp(key, "name") == 0) {
			copy_string(device->name, sizeof(device->name), value);
		} else if (strcmp(key, "dtb") == 0) {
			copy_string(device->dtb, sizeof(device->dtb), value);
		} else if (strcmp(key, "dtb_rev6") == 0) {
			copy_string(device->dtb_rev6, sizeof(device->dtb_rev6), value);
		} else if (strcmp(key, "panel") == 0) {
			copy_string(device->panel, sizeof(device->panel), value);
		} else if (strcmp(key, "width") == 0) {
			int width = atoi(value);
			if (width > 0) {
				device->width = width;
			}
		} else if (strcmp(key, "height") == 0) {
			int height = atoi(value);
			if (height > 0) {
				device->height = height;
			}
		} else if (strcmp(key, "swap_xy") == 0) {
			device->swap_xy = strcmp(value, "false") != 0 &&
				strcmp(value, "0") != 0;
			device->swap_xy_set = true;
		} else if (strcmp(key, "has_stick") == 0) {
			device->has_stick = strcmp(value, "false") != 0 &&
				strcmp(value, "0") != 0;
		} else if (strcmp(key, "pointer_deadzone") == 0) {
			double deadzone = atof(value);
			if (deadzone > 0.0) {
				device->pointer_deadzone = deadzone;
			}
		} else if (strcmp(key, "pointer_curve") == 0) {
			double curve = atof(value);
			if (curve > 0.0) {
				device->pointer_curve = curve;
			}
		} else if (strcmp(key, "pointer_max_speed") == 0) {
			double speed = atof(value);
			if (speed > 0.0) {
				device->pointer_max_speed = speed;
			}
		} else if (strcmp(key, "match") == 0) {
			copy_string(match, match_size, value);
		}
	}
	fclose(file);
	return true;
}

static void normalize(char *text) {
	for (char *cursor = text; *cursor != '\0'; cursor++) {
		*cursor = (char)tolower((unsigned char)*cursor);
	}
}

static bool path_is_regular(const char *path) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return false;
	}
	fclose(file);
	return true;
}

static bool load_profile_by_id(const char *directory, const char *id,
		struct kx_device *device, char *loaded, size_t loaded_size) {
	char path[512];
	snprintf(path, sizeof(path), "%s/%s.conf", directory, id);
	if (!path_is_regular(path)) {
		return false;
	}
	char match[KX_DEVICE_MATCH_MAX];
	if (!load_profile(path, device, match, sizeof(match))) {
		return false;
	}
	device->matched = true;
	copy_string(loaded, loaded_size, path);
	return true;
}

static bool scan_profiles(const char *directory, const char *identity,
		struct kx_device *device, char *loaded, size_t loaded_size) {
	DIR *dir = opendir(directory);
	if (dir == NULL) {
		return false;
	}
	size_t best_length = 0;
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL) {
		size_t name_length = strlen(entry->d_name);
		if (name_length < 6 ||
				strcmp(entry->d_name + name_length - 5, ".conf") != 0) {
			continue;
		}
		char path[512];
		snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
		char match[KX_DEVICE_MATCH_MAX];
		if (!read_profile_value(path, "match", match, sizeof(match))) {
			continue;
		}
		char tokens[KX_DEVICE_MATCH_MAX];
		copy_string(tokens, sizeof(tokens), match);
		char *save = NULL;
		for (char *token = strtok_r(tokens, "|,", &save); token != NULL;
				token = strtok_r(NULL, "|,", &save)) {
			char *candidate = trim(token);
			normalize(candidate);
			size_t candidate_length = strlen(candidate);
			if (candidate_length == 0 || candidate_length <= best_length ||
					strstr(identity, candidate) == NULL) {
				continue;
			}
			if (!load_profile(path, device, match, sizeof(match))) {
				continue;
			}
			device->matched = true;
			best_length = candidate_length;
			copy_string(loaded, loaded_size, path);
		}
	}
	closedir(dir);
	return best_length > 0;
}

static void build_identity(char *identity, size_t size) {
	char buffer[KX_DEVICE_IDENTITY_MAX];
	identity[0] = '\0';
	const char *files[] = {
		"/proc/device-tree/keynux-dt-id",
		"/proc/device-tree/model",
		"/proc/device-tree/compatible",
	};
	for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
		if (!read_text_file(files[i], buffer, sizeof(buffer))) {
			continue;
		}
		if (identity[0] != '\0') {
			strncat(identity, " ", size - strlen(identity) - 1);
		}
		strncat(identity, buffer, size - strlen(identity) - 1);
	}
	normalize(identity);
}

void kx_device_detect(struct kx_device *device) {
	if (device == NULL) {
		return;
	}
	memset(device, 0, sizeof(*device));
	copy_string(device->id, sizeof(device->id), "generic");
	copy_string(device->name, sizeof(device->name), "Generic H700");
	device->width = 640;
	device->height = 480;
	device->swap_xy = true;
	device->has_stick = true;
	device->pointer_deadzone = 0.14;
	device->pointer_curve = 1.6;
	device->pointer_max_speed = 900.0;

	const char *override_dir = getenv("KEYNUX_DEVICE_DIR");
	const char *directories[3] = {
		override_dir,
		"/etc/keynux/devices",
		"/usr/share/keynux/devices",
	};
	char loaded[512] = "";

	const char *explicit_id = getenv("KEYNUX_DEVICE");
	if (explicit_id != NULL && *explicit_id != '\0') {
		for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]);
				i++) {
			if (directories[i] == NULL || *directories[i] == '\0') {
				continue;
			}
			if (load_profile_by_id(directories[i], explicit_id, device,
					loaded, sizeof(loaded))) {
				break;
			}
		}
		if (device->matched) {
			wlr_log(WLR_INFO, "机型：%s（%s），配置文件：%s",
				device->name, device->id, loaded);
			return;
		}
		wlr_log(WLR_INFO, "环境变量指定的机型 %s 没有描述文件", explicit_id);
	}

	char identity[KX_DEVICE_IDENTITY_MAX];
	build_identity(identity, sizeof(identity));
	if (identity[0] != '\0') {
		for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]);
				i++) {
			if (directories[i] == NULL || *directories[i] == '\0') {
				continue;
			}
			if (scan_profiles(directories[i], identity, device, loaded,
					sizeof(loaded))) {
				break;
			}
		}
	}
	if (!device->matched) {
		char fallback_id[KX_DEVICE_ID_MAX];
		if (read_text_file("/etc/keynux/device", fallback_id,
				sizeof(fallback_id))) {
			char *text = trim(fallback_id);
			for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]);
					i++) {
				if (directories[i] == NULL || *directories[i] == '\0') {
					continue;
				}
				if (load_profile_by_id(directories[i], text, device, loaded,
						sizeof(loaded))) {
					break;
				}
			}
		}
	}
	if (device->matched) {
		wlr_log(WLR_INFO, "机型：%s（%s），配置文件：%s", device->name,
			device->id, loaded);
	} else {
		wlr_log(WLR_INFO, "机型描述未命中，采用通用 H700 默认值");
	}
}

void kx_device_apply_config(const struct kx_device *device,
		struct kx_config *config) {
	if (device == NULL || config == NULL) {
		return;
	}
	if (device->width > 0) {
		config->default_width = device->width;
	}
	if (device->height > 0) {
		config->default_height = device->height;
	}
	if (device->swap_xy_set) {
		config->swap_xy = device->swap_xy;
	}
	if (device->pointer_deadzone > 0.0) {
		config->pointer_deadzone = device->pointer_deadzone;
	}
	if (device->pointer_curve > 0.0) {
		config->pointer_curve = device->pointer_curve;
	}
	if (device->pointer_max_speed > 0.0) {
		config->pointer_max_speed = device->pointer_max_speed;
	}
}
