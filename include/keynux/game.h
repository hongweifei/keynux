/* 游戏直通：全屏窗口独占输出、隐藏桌面层、输入不再被组合键截获 */
#pragma once

#include <stdbool.h>

struct kx_server;
struct kx_view;

bool kx_game_enter(struct kx_server *server, struct kx_view *view);
void kx_game_exit(struct kx_server *server);
bool kx_game_is_active(struct kx_server *server);
