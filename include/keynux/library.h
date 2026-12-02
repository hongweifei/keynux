/* 本地游戏库：扫描 ROM 目录并按扩展名选择 RetroArch 核心。 */
#pragma once

#include <stdbool.h>

#define KX_GAME_MAX 256

struct kx_game {
	char title[96];
	char path[512];
	char system[24];
	char core[64];
	bool core_available;
};

struct kx_game_list {
	struct kx_game games[KX_GAME_MAX];
	int count;
};

/* game_dirs 为冒号分隔的目录列表，core_dir 为 libretro 核心目录。 */
void kx_games_init(const char *game_dirs, const char *core_dir);
void kx_games_reload(void);
struct kx_game_list *kx_games_get(void);

/* 通过 keynux-launch 与 RetroArch 启动；退出后请求重新打开游戏库。 */
bool kx_game_launch(const struct kx_game *game);
