#include "ui_internal.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct kx_app_list app_list;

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

static void strip_field_codes(char *exec) {
	char output[384];
	size_t used = 0;
	for (size_t i = 0; exec[i] != '\0' && used + 1 < sizeof(output); i++) {
		if (exec[i] == '%' && exec[i + 1] != '\0') {
			char code = exec[i + 1];
			if (strchr("fFuUdDnNickvm", code) != NULL) {
				i++;
				continue;
			}
			if (code == '%') {
				output[used++] = '%';
				i++;
				continue;
			}
		}
		output[used++] = exec[i];
	}
	output[used] = '\0';
	trim(output);
	snprintf(exec, 384, "%s", output);
}

static bool duplicate(const char *exec) {
	for (int i = 0; i < app_list.count; i++) {
		if (strcmp(app_list.apps[i].exec, exec) == 0) {
			return true;
		}
	}
	return false;
}

static void copy_profile(const char *profile, char *out, size_t size) {
	out[0] = '\0';
	if (profile == NULL || *profile == '\0' || strlen(profile) >= size ||
			strcmp(profile, ".") == 0 || strcmp(profile, "..") == 0 ||
			(!isalnum((unsigned char)profile[0]) && profile[0] != '_')) {
		return;
	}
	for (const unsigned char *cursor = (const unsigned char *)profile;
			*cursor != '\0'; cursor++) {
		if (!((*cursor >= 'a' && *cursor <= 'z') ||
				(*cursor >= 'A' && *cursor <= 'Z') ||
				(*cursor >= '0' && *cursor <= '9') ||
				*cursor == '_' || *cursor == '-' || *cursor == '.')) {
			return;
		}
	}
	snprintf(out, size, "%s", profile);
}

static const char *next_exec_token(const char *cursor, char *token,
		size_t size) {
	if (cursor == NULL) {
		return NULL;
	}
	while (*cursor == ' ' || *cursor == '\t') {
		cursor++;
	}
	if (*cursor == '\0') {
		return NULL;
	}
	size_t used = 0;
	if (*cursor == '"' || *cursor == '\'') {
		char quote = *cursor++;
		while (*cursor != '\0' && *cursor != quote) {
			if (*cursor == '\\' && cursor[1] != '\0') {
				cursor++;
			}
			if (used + 1 < size) {
				token[used++] = *cursor;
			}
			cursor++;
		}
		if (*cursor == quote) {
			cursor++;
		}
	} else {
		while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
			if (*cursor == '\\' && cursor[1] != '\0') {
				cursor++;
			}
			if (used + 1 < size) {
				token[used++] = *cursor;
			}
			cursor++;
		}
	}
	token[used] = '\0';
	return cursor;
}

static void infer_profile(const char *command, char *out, size_t size) {
	out[0] = '\0';
	if (command == NULL || *command == '\0') {
		return;
	}
	const char *cursor = command;
	char token[128];
	bool env = false;
	while ((cursor = next_exec_token(cursor, token, sizeof(token))) != NULL) {
		if (!env && strcmp(token, "env") == 0) {
			env = true;
			continue;
		}
		if (env) {
			if (strcmp(token, "--") == 0) {
				env = false;
				continue;
			}
			if (token[0] == '-' || strchr(token, '=') != NULL) {
				continue;
			}
		}
		if (strcmp(token, "sh") == 0 || strcmp(token, "bash") == 0 ||
				strcmp(token, "dash") == 0) {
			return;
		}
		const char *base = strrchr(token, '/');
		base = base != NULL ? base + 1 : token;
		copy_profile(base, out, size);
		return;
	}
}

static void add_app(const char *name, const char *exec, const char *comment,
		const char *profile) {
	if (app_list.count >= KX_UI_MAX_APPS || name == NULL || exec == NULL ||
			*name == '\0' || *exec == '\0' || duplicate(exec)) {
		return;
	}
	struct kx_app *app = &app_list.apps[app_list.count++];
	snprintf(app->name, sizeof(app->name), "%s", name);
	snprintf(app->exec, sizeof(app->exec), "%s", exec);
	snprintf(app->comment, sizeof(app->comment), "%s",
		comment != NULL ? comment : "应用");
	copy_profile(profile, app->profile, sizeof(app->profile));
}

static void load_desktop(const char *path) {
	FILE *file = fopen(path, "r");
	if (file == NULL) {
		return;
	}
	char name[64] = "";
	char local_name[64] = "";
	char exec[384] = "";
	char comment[96] = "";
	char profile[32] = "";
	bool no_display = false;
	bool terminal = false;
	bool application = false;
	bool entry = false;
	char line[512];

	while (fgets(line, sizeof(line), file) != NULL) {
		trim(line);
		if (strcmp(line, "[Desktop Entry]") == 0) {
			entry = true;
			continue;
		}
		if (line[0] == '[') {
			entry = false;
			continue;
		}
		if (!entry) {
			continue;
		}
		if (strncmp(line, "Type=", 5) == 0) {
			application = strcmp(line + 5, "Application") == 0;
		} else if (strncmp(line, "Name[zh_CN]=", 12) == 0) {
			snprintf(local_name, sizeof(local_name), "%s", line + 12);
		} else if (strncmp(line, "Name=", 5) == 0 && name[0] == '\0') {
			snprintf(name, sizeof(name), "%s", line + 5);
		} else if (strncmp(line, "Exec=", 5) == 0 && exec[0] == '\0') {
			snprintf(exec, sizeof(exec), "%s", line + 5);
		} else if (strncmp(line, "X-Keynux-Profile=",
				sizeof("X-Keynux-Profile=") - 1) == 0) {
			snprintf(profile, sizeof(profile), "%s",
				line + sizeof("X-Keynux-Profile=") - 1);
		} else if (strncmp(line, "Comment[zh_CN]=", 15) == 0) {
			snprintf(comment, sizeof(comment), "%s", line + 15);
		} else if (strncmp(line, "Comment=", 8) == 0 && comment[0] == '\0') {
			snprintf(comment, sizeof(comment), "%s", line + 8);
		} else if (strcmp(line, "NoDisplay=true") == 0) {
			no_display = true;
		} else if (strcmp(line, "Terminal=true") == 0) {
			terminal = true;
		}
	}
	fclose(file);

	if (!application || no_display || name[0] == '\0' || exec[0] == '\0') {
		return;
	}
	strip_field_codes(exec);
	if (strcmp(exec, "foot --server") == 0 || strcmp(exec, "footclient") == 0) {
		return;
	}
	char selected[32];
	copy_profile(profile, selected, sizeof(selected));
	if (selected[0] == '\0') {
		const char *command = exec;
		if (terminal) {
			const char *marker = strstr(exec, "-e ");
			if (marker != NULL) {
				command = marker + 3;
			}
		}
		infer_profile(command, selected, sizeof(selected));
	}
	const char *display_name = local_name[0] != '\0' ? local_name : name;
	if (terminal) {
		char wrapped[392];
		snprintf(wrapped, sizeof(wrapped), "foot -e %s", exec);
		add_app(display_name, wrapped, comment, selected);
	} else {
		add_app(display_name, exec, comment, selected);
	}
}

static void scan_dir(const char *path) {
	DIR *directory = opendir(path);
	if (directory == NULL) {
		return;
	}
	struct dirent *entry;
	while ((entry = readdir(directory)) != NULL) {
		size_t length = strlen(entry->d_name);
		if (length < 9 || strcmp(entry->d_name + length - 8, ".desktop") != 0) {
			continue;
		}
		char full[512];
		snprintf(full, sizeof(full), "%s/%s", path, entry->d_name);
		load_desktop(full);
	}
	closedir(directory);
}

static int compare_apps(const void *left, const void *right) {
	const struct kx_app *a = left;
	const struct kx_app *b = right;
	return strcmp(a->name, b->name);
}

void kx_apps_reload(void) {
	app_list.count = 0;

	const char *terminal = getenv("KEYNUX_TERMINAL");
	if (terminal == NULL || *terminal == '\0') {
		terminal = "foot";
	}
	add_app("终端", terminal, "命令行", "");
	add_app("设置", KX_UI_SETTINGS_EXEC, "显示、布局与指针", "");
	add_app("应用管理", KX_UI_APPMGR_EXEC, "安装、卸载与更新", "");

	const char *home = getenv("HOME");
	char user_dir[512];
	if (home != NULL) {
		snprintf(user_dir, sizeof(user_dir),
			"%s/.local/share/applications", home);
		scan_dir(user_dir);
	}
	scan_dir("/usr/local/share/applications");
	scan_dir("/usr/share/applications");

	qsort(app_list.apps, app_list.count, sizeof(app_list.apps[0]),
		compare_apps);
}

struct kx_app_list *kx_apps_get(void) {
	if (app_list.count == 0) {
		kx_apps_reload();
	}
	return &app_list;
}
