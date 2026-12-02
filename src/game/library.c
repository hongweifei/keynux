#include "keynux/library.h"

#include "keynux/focus.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define KX_DEFAULT_GAME_DIRS "/roms:/home/keynux/roms"
#define KX_DEFAULT_CORE_DIR "/usr/lib/libretro"

struct core_rule {
	const char *extension;
	const char *system;
	const char *core;
};

static const struct core_rule core_rules[] = {
	{"nes", "NES", "nestopia_libretro.so"},
	{"fds", "FDS", "nestopia_libretro.so"},
	{"sfc", "SFC", "snes9x_libretro.so"},
	{"smc", "SFC", "snes9x_libretro.so"},
	{"gb", "GB", "gambatte_libretro.so"},
	{"gbc", "GBC", "gambatte_libretro.so"},
	{"gba", "GBA", "mgba_libretro.so"},
	{"md", "MD", "genesis_plus_gx_libretro.so"},
	{"gen", "MD", "genesis_plus_gx_libretro.so"},
	{"smd", "MD", "genesis_plus_gx_libretro.so"},
	{"sms", "SMS", "genesis_plus_gx_libretro.so"},
	{"gg", "GG", "genesis_plus_gx_libretro.so"},
	{"cue", "PS1", "pcsx_rearmed_libretro.so"},
	{"chd", "PS1", "pcsx_rearmed_libretro.so"},
	{"pbp", "PS1", "pcsx_rearmed_libretro.so"},
	{"m3u", "PS1", "pcsx_rearmed_libretro.so"},
	{"n64", "N64", "mupen64plus_next_libretro.so"},
	{"z64", "N64", "mupen64plus_next_libretro.so"},
	{"v64", "N64", "mupen64plus_next_libretro.so"},
	{"pce", "PCE", "mednafen_pce_libretro.so"},
	{"zip", "ARC", "fbalpha2012_libretro.so"},
};

static struct kx_game_list game_list;
static char *configured_dirs;
static char *configured_core_dir;
static bool initialized;
static bool loaded;

static const struct core_rule *rule_for(const char *path) {
	const char *base = strrchr(path, '/');
	base = base != NULL ? base + 1 : path;
	const char *dot = strrchr(base, '.');
	if (dot == NULL || dot[1] == '\0') {
		return NULL;
	}
	for (size_t i = 0; i < sizeof(core_rules) / sizeof(core_rules[0]); i++) {
		if (strcasecmp(dot + 1, core_rules[i].extension) == 0) {
			return &core_rules[i];
		}
	}
	return NULL;
}

static void copy_string(char *target, size_t size, const char *source) {
	if (size == 0) {
		return;
	}
	snprintf(target, size, "%s", source != NULL ? source : "");
}

static void add_game(const char *path, const struct core_rule *rule) {
	if (game_list.count >= KX_GAME_MAX || path == NULL || rule == NULL) {
		return;
	}
	if (strlen(path) >= sizeof(game_list.games[0].path)) {
		return;
	}
	for (int i = 0; i < game_list.count; i++) {
		if (strcmp(game_list.games[i].path, path) == 0) {
			return;
		}
	}

	struct kx_game *game = &game_list.games[game_list.count];
	memset(game, 0, sizeof(*game));
	copy_string(game->path, sizeof(game->path), path);
	copy_string(game->system, sizeof(game->system), rule->system);
	copy_string(game->core, sizeof(game->core), rule->core);

	const char *base = strrchr(path, '/');
	base = base != NULL ? base + 1 : path;
	size_t title_length = strcspn(base, ".");
	if (title_length >= sizeof(game->title)) {
		title_length = sizeof(game->title) - 1;
	}
	for (size_t i = 0; i < title_length; i++) {
		game->title[i] = base[i] == '_' ? ' ' : base[i];
	}
	game->title[title_length] = '\0';

	char core_path[768];
	snprintf(core_path, sizeof(core_path), "%s/%s",
		configured_core_dir != NULL ? configured_core_dir : KX_DEFAULT_CORE_DIR,
		rule->core);
	game->core_available = access(core_path, R_OK) == 0;
	game_list.count++;
}

static void scan_dir(const char *directory, int depth) {
	DIR *dir = opendir(directory);
	if (dir == NULL) {
		return;
	}
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL) {
		if (entry->d_name[0] == '.') {
			continue;
		}
		char path[1024];
		int written = snprintf(path, sizeof(path), "%s/%s", directory,
			entry->d_name);
		if (written < 0 || (size_t)written >= sizeof(path)) {
			continue;
		}
		struct stat info;
		if (lstat(path, &info) != 0 || S_ISLNK(info.st_mode)) {
			continue;
		}
		if (S_ISDIR(info.st_mode)) {
			if (depth < 4) {
				scan_dir(path, depth + 1);
			}
			continue;
		}
		if (!S_ISREG(info.st_mode)) {
			continue;
		}
		const struct core_rule *rule = rule_for(path);
		if (rule != NULL) {
			add_game(path, rule);
		}
	}
	closedir(dir);
}

static int compare_games(const void *left, const void *right) {
	const struct kx_game *a = left;
	const struct kx_game *b = right;
	return strcasecmp(a->title, b->title);
}

void kx_games_init(const char *game_dirs, const char *core_dir) {
	free(configured_dirs);
	free(configured_core_dir);
	configured_dirs = strdup(game_dirs != NULL && *game_dirs != '\0'
		? game_dirs : KX_DEFAULT_GAME_DIRS);
	configured_core_dir = strdup(core_dir != NULL && *core_dir != '\0'
		? core_dir : KX_DEFAULT_CORE_DIR);
	initialized = true;
	loaded = false;
	game_list.count = 0;
}

void kx_games_reload(void) {
	game_list.count = 0;
	loaded = true;
	if (!initialized) {
		kx_games_init(NULL, NULL);
	}
	if (configured_dirs == NULL) {
		return;
	}
	char dirs[1024];
	copy_string(dirs, sizeof(dirs), configured_dirs);
	char *save = NULL;
	for (char *dir = strtok_r(dirs, ":", &save); dir != NULL;
			dir = strtok_r(NULL, ":", &save)) {
		if (*dir != '\0') {
			scan_dir(dir, 0);
		}
	}
	qsort(game_list.games, game_list.count, sizeof(game_list.games[0]),
		compare_games);
}

struct kx_game_list *kx_games_get(void) {
	if (!initialized) {
		kx_games_init(NULL, NULL);
	}
	if (!loaded) {
		kx_games_reload();
	}
	return &game_list;
}

static void append_quoted(char *output, size_t size, const char *text) {
	size_t used = strlen(output);
	if (used + 2 >= size) {
		return;
	}
	output[used++] = '\'';
	for (const char *cursor = text; *cursor != '\0' && used + 5 < size;
			cursor++) {
		if (*cursor == '\'') {
			memcpy(output + used, "'\\''", 4);
			used += 4;
		} else {
			output[used++] = *cursor;
		}
	}
	output[used++] = '\'';
	output[used] = '\0';
}

bool kx_game_launch(const struct kx_game *game) {
	if (game == NULL || !game->core_available || game->path[0] == '\0' ||
			game->core[0] == '\0') {
		return false;
	}
	char core_path[768];
	snprintf(core_path, sizeof(core_path), "%s/%s",
		configured_core_dir != NULL ? configured_core_dir : KX_DEFAULT_CORE_DIR,
		game->core);
	if (access(core_path, R_OK) != 0) {
		return false;
	}

	char command[2048] = "";
	if (access("/usr/bin/keynux-launch", X_OK) == 0) {
		strncat(command, "/usr/bin/keynux-launch retroarch -f -L ",
			sizeof(command) - strlen(command) - 1);
	} else {
		strncat(command, "retroarch -f -L ",
			sizeof(command) - strlen(command) - 1);
	}
	append_quoted(command, sizeof(command), core_path);
	strncat(command, " ", sizeof(command) - strlen(command) - 1);
	append_quoted(command, sizeof(command), game->path);
	strncat(command, "; ", sizeof(command) - strlen(command) - 1);
	if (access("/usr/bin/keynuxctl", X_OK) == 0) {
		strncat(command, "/usr/bin/keynuxctl",
			sizeof(command) - strlen(command) - 1);
	} else {
		strncat(command, "keynuxctl",
			sizeof(command) - strlen(command) - 1);
	}
	strncat(command, " launcher.games",
		sizeof(command) - strlen(command) - 1);
	kx_spawn(command);
	return true;
}
