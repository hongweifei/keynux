#include "keynux/core.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/stat.h>

#include <wlr/util/log.h>

#define KX_DEFAULT_TERMINAL "foot"
#define KX_DEFAULT_OSK "wvkbd-mobintl -L 150 --hidden"
#define KX_DEFAULT_GAME_DIRS "/roms:/home/keynux/roms"
#define KX_DEFAULT_CORE_DIR "/usr/lib/libretro"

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

static char **dup_string(char **slot, const char *value) {
	free(*slot);
	*slot = strdup(value);
	return slot;
}

void kx_config_init(struct kx_config *config) {
	memset(config, 0, sizeof(*config));
	config->terminal = strdup(KX_DEFAULT_TERMINAL);
	config->osk_command = strdup(KX_DEFAULT_OSK);
	config->ime_command = strdup("");
	config->font_path = strdup("/usr/share/fonts/keynux/KeynuxSans.otf");
	config->game_dirs = strdup(KX_DEFAULT_GAME_DIRS);
	config->core_dir = strdup(KX_DEFAULT_CORE_DIR);
	config->keyboard_model = strdup("");
	config->keyboard_layout = strdup("");
	config->keyboard_variant = strdup("");
	config->keyboard_options = strdup("");
	config->default_width = 640;
	config->default_height = 480;
	config->layout_mode = KX_LAYOUT_TABBED;
	config->scale_mode = KX_SCALE_NATIVE;
	config->pointer_deadzone = 0.14;
	config->pointer_curve = 1.6;
	config->pointer_max_speed = 900.0;
	config->pointer_tap_hold_ms = 2500;
	config->swap_xy = true;
	config->power_key_action = KX_POWER_KEY_MENU;
	config->lid_action = KX_LID_SUSPEND;
	config->lid_suspend_delay_ms = 1200;
	config->low_battery_percent = 10;
	config->critical_battery_percent = 3;
}

static void parse_pair(struct kx_config *config, const char *key,
		const char *value) {
	if (strcmp(key, "terminal") == 0) {
		dup_string(&config->terminal, value);
	} else if (strcmp(key, "osk_command") == 0) {
		dup_string(&config->osk_command, value);
	} else if (strcmp(key, "ime_command") == 0) {
		dup_string(&config->ime_command, value);
	} else if (strcmp(key, "font_path") == 0) {
		dup_string(&config->font_path, value);
	} else if (strcmp(key, "game_dirs") == 0) {
		dup_string(&config->game_dirs, value);
	} else if (strcmp(key, "core_dir") == 0) {
		dup_string(&config->core_dir, value);
	} else if (strcmp(key, "keyboard_model") == 0) {
		dup_string(&config->keyboard_model, value);
	} else if (strcmp(key, "keyboard_layout") == 0) {
		dup_string(&config->keyboard_layout, value);
	} else if (strcmp(key, "keyboard_variant") == 0) {
		dup_string(&config->keyboard_variant, value);
	} else if (strcmp(key, "keyboard_options") == 0) {
		dup_string(&config->keyboard_options, value);
	} else if (strcmp(key, "default_width") == 0) {
		config->default_width = atoi(value);
	} else if (strcmp(key, "default_height") == 0) {
		config->default_height = atoi(value);
	} else if (strcmp(key, "swap_xy") == 0) {
		config->swap_xy = strcmp(value, "false") != 0 &&
			strcmp(value, "0") != 0;
	} else if (strcmp(key, "layout_mode") == 0) {
		config->layout_mode = strcmp(value, "kiosk") == 0
			? KX_LAYOUT_KIOSK : KX_LAYOUT_TABBED;
	} else if (strcmp(key, "scale_mode") == 0) {
		if (strcmp(value, "fit") == 0) {
			config->scale_mode = KX_SCALE_FIT;
		} else if (strcmp(value, "stretch") == 0) {
			config->scale_mode = KX_SCALE_STRETCH;
		} else {
			config->scale_mode = KX_SCALE_NATIVE;
		}
	} else if (strcmp(key, "pointer_deadzone") == 0) {
		config->pointer_deadzone = atof(value);
	} else if (strcmp(key, "pointer_curve") == 0) {
		config->pointer_curve = atof(value);
	} else if (strcmp(key, "pointer_max_speed") == 0) {
		config->pointer_max_speed = atof(value);
	} else if (strcmp(key, "pointer_tap_hold_ms") == 0) {
		config->pointer_tap_hold_ms = atoi(value);
	} else if (strcmp(key, "power_key_action") == 0) {
		config->power_key_action = strcmp(value, "suspend") == 0
			? KX_POWER_KEY_SUSPEND : KX_POWER_KEY_MENU;
	} else if (strcmp(key, "lid_action") == 0) {
		config->lid_action = strcmp(value, "ignore") == 0
			? KX_LID_IGNORE : KX_LID_SUSPEND;
	} else if (strcmp(key, "lid_suspend_delay_ms") == 0) {
		config->lid_suspend_delay_ms = atoi(value);
	} else if (strcmp(key, "low_battery_percent") == 0) {
		config->low_battery_percent = atoi(value);
	} else if (strcmp(key, "critical_battery_percent") == 0) {
		config->critical_battery_percent = atoi(value);
	} else {
		wlr_log(WLR_DEBUG, "配置项 %s 不在支持范围，采用默认值", key);
	}
}

void kx_config_load(struct kx_config *config, const char *path) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		wlr_log(WLR_INFO, "配置文件 %s 缺失，采用内置默认值", path);
		return;
	}

	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		char *text = trim(line);
		if (*text == '\0' || *text == '#' || *text == '[') {
			continue;
		}
		char *sep = strchr(text, '=');
		if (sep == NULL) {
			continue;
		}
		*sep = '\0';
		char *key = trim(text);
		char *value = trim(sep + 1);
		parse_pair(config, key, value);
	}
	fclose(file);

	if (config->pointer_deadzone < 0.0) {
		config->pointer_deadzone = 0.0;
	}
	if (config->pointer_deadzone > 0.9) {
		config->pointer_deadzone = 0.9;
	}
	if (config->pointer_curve < 0.5) {
		config->pointer_curve = 0.5;
	}
	if (config->pointer_curve > 4.0) {
		config->pointer_curve = 4.0;
	}
	if (config->pointer_max_speed < 100.0) {
		config->pointer_max_speed = 100.0;
	}
	if (config->pointer_max_speed > 3000.0) {
		config->pointer_max_speed = 3000.0;
	}
	if (config->lid_suspend_delay_ms < 200) {
		config->lid_suspend_delay_ms = 200;
	}
	if (config->lid_suspend_delay_ms > 10000) {
		config->lid_suspend_delay_ms = 10000;
	}
	if (config->low_battery_percent < 0) {
		config->low_battery_percent = 0;
	}
	if (config->low_battery_percent > 50) {
		config->low_battery_percent = 50;
	}
	if (config->critical_battery_percent < 0) {
		config->critical_battery_percent = 0;
	}
	if (config->critical_battery_percent > config->low_battery_percent) {
		config->critical_battery_percent = config->low_battery_percent;
	}
}

void kx_config_export_keyboard(const struct kx_config *config) {
	if (config == NULL) {
		return;
	}
	if (config->keyboard_model != NULL && *config->keyboard_model != '\0') {
		setenv("XKB_DEFAULT_MODEL", config->keyboard_model, 1);
	}
	if (config->keyboard_layout != NULL && *config->keyboard_layout != '\0') {
		setenv("XKB_DEFAULT_LAYOUT", config->keyboard_layout, 1);
	}
	if (config->keyboard_variant != NULL && *config->keyboard_variant != '\0') {
		setenv("XKB_DEFAULT_VARIANT", config->keyboard_variant, 1);
	}
	if (config->keyboard_options != NULL && *config->keyboard_options != '\0') {
		setenv("XKB_DEFAULT_OPTIONS", config->keyboard_options, 1);
	}
}

bool kx_config_user_path(char *out, size_t size) {
	if (out == NULL || size == 0) {
		return false;
	}
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	int length;
	if (xdg != NULL && *xdg != '\0') {
		length = snprintf(out, size, "%s/keynux/keynux.conf", xdg);
	} else if (home != NULL && *home != '\0') {
		length = snprintf(out, size,
			"%s/.config/keynux/keynux.conf", home);
	} else {
		return false;
	}
	return length > 0 && (size_t)length < size;
}

static bool make_parent_dirs(const char *path) {
	char directory[512];
	int length = snprintf(directory, sizeof(directory), "%s", path);
	if (length <= 0 || (size_t)length >= sizeof(directory)) {
		return false;
	}
	char *slash = strrchr(directory, '/');
	if (slash == NULL || slash == directory) {
		return false;
	}
	*slash = '\0';
	for (char *cursor = directory + 1; *cursor != '\0'; cursor++) {
		if (*cursor != '/') {
			continue;
		}
		*cursor = '\0';
		if (mkdir(directory, 0700) != 0 && errno != EEXIST) {
			return false;
		}
		*cursor = '/';
	}
	if (mkdir(directory, 0700) != 0 && errno != EEXIST) {
		return false;
	}
	return true;
}

static const char *layout_value(enum kx_layout_mode mode) {
	return mode == KX_LAYOUT_KIOSK ? "kiosk" : "tabbed";
}

static const char *scale_value(enum kx_scale_mode mode) {
	switch (mode) {
	case KX_SCALE_FIT:
		return "fit";
	case KX_SCALE_STRETCH:
		return "stretch";
	default:
		return "native";
	}
}

bool kx_config_save(const struct kx_config *config, const char *path) {
	if (config == NULL || path == NULL || *path == '\0') {
		return false;
	}
	if (!make_parent_dirs(path)) {
		wlr_log(WLR_ERROR, "无法创建配置目录：%s", path);
		return false;
	}

	char temporary[640];
	int length = snprintf(temporary, sizeof(temporary), "%s.tmp", path);
	if (length <= 0 || (size_t)length >= sizeof(temporary)) {
		return false;
	}
	FILE *file = fopen(temporary, "w");
	if (file == NULL) {
		wlr_log_errno(WLR_ERROR, "无法写入配置 %s", temporary);
		return false;
	}

	fprintf(file, "# Keynux 用户设置：由设置中心保存，覆盖系统配置。\n\n");
	fprintf(file, "terminal = %s\n", config->terminal != NULL
		? config->terminal : "");
	fprintf(file, "osk_command = %s\n", config->osk_command != NULL
		? config->osk_command : "");
	fprintf(file, "font_path = %s\n", config->font_path != NULL
		? config->font_path : "");
	fprintf(file, "keyboard_model = %s\n",
		config->keyboard_model != NULL ? config->keyboard_model : "");
	fprintf(file, "keyboard_layout = %s\n",
		config->keyboard_layout != NULL ? config->keyboard_layout : "");
	fprintf(file, "keyboard_variant = %s\n",
		config->keyboard_variant != NULL ? config->keyboard_variant : "");
	fprintf(file, "keyboard_options = %s\n",
		config->keyboard_options != NULL ? config->keyboard_options : "");
	fprintf(file, "default_width = %d\n", config->default_width);
	fprintf(file, "default_height = %d\n", config->default_height);
	fprintf(file, "layout_mode = %s\n", layout_value(config->layout_mode));
	fprintf(file, "scale_mode = %s\n", scale_value(config->scale_mode));
	fprintf(file, "pointer_deadzone = %.3f\n", config->pointer_deadzone);
	fprintf(file, "pointer_curve = %.3f\n", config->pointer_curve);
	fprintf(file, "pointer_max_speed = %.1f\n", config->pointer_max_speed);
	fprintf(file, "pointer_tap_hold_ms = %d\n", config->pointer_tap_hold_ms);
	fprintf(file, "swap_xy = %s\n", config->swap_xy ? "true" : "false");
	fprintf(file, "power_key_action = %s\n",
		config->power_key_action == KX_POWER_KEY_SUSPEND
			? "suspend" : "menu");
	fprintf(file, "lid_action = %s\n",
		config->lid_action == KX_LID_IGNORE ? "ignore" : "suspend");
	fprintf(file, "lid_suspend_delay_ms = %d\n",
		config->lid_suspend_delay_ms);
	fprintf(file, "low_battery_percent = %d\n",
		config->low_battery_percent);
	fprintf(file, "critical_battery_percent = %d\n",
		config->critical_battery_percent);

	bool ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
	if (fclose(file) != 0) {
		ok = false;
	}
	if (!ok) {
		wlr_log_errno(WLR_ERROR, "写入配置失败：%s", temporary);
		unlink(temporary);
		return false;
	}
	if (chmod(temporary, 0600) != 0) {
		wlr_log(WLR_INFO, "无法设置配置权限：%s", temporary);
	}
	if (rename(temporary, path) != 0) {
		wlr_log_errno(WLR_ERROR, "无法替换配置：%s", path);
		unlink(temporary);
		return false;
	}
	wlr_log(WLR_INFO, "配置已保存到 %s", path);
	return true;
}

void kx_config_finish(struct kx_config *config) {
	free(config->terminal);
	free(config->osk_command);
	free(config->ime_command);
	free(config->font_path);
	free(config->game_dirs);
	free(config->core_dir);
	free(config->keyboard_model);
	free(config->keyboard_layout);
	free(config->keyboard_variant);
	free(config->keyboard_options);
	config->terminal = NULL;
	config->osk_command = NULL;
	config->ime_command = NULL;
	config->font_path = NULL;
	config->game_dirs = NULL;
	config->core_dir = NULL;
	config->keyboard_model = NULL;
	config->keyboard_layout = NULL;
	config->keyboard_variant = NULL;
	config->keyboard_options = NULL;
}
