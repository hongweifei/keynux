/* 配置文件解析与用户覆盖保存。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

struct kx_config;

void kx_config_init(struct kx_config *config);
void kx_config_load(struct kx_config *config, const char *path);
void kx_config_finish(struct kx_config *config);

/* 用户覆盖配置：$XDG_CONFIG_HOME/keynux/keynux.conf，
 * 未设置 XDG_CONFIG_HOME 时使用 ~/.config/keynux/keynux.conf。 */
bool kx_config_user_path(char *out, size_t size);
/* 把键盘布局写入 XKB_DEFAULT_*，供合成器内部与子进程共用。 */
void kx_config_export_keyboard(const struct kx_config *config);
/* 原子写入完整配置，供设置中心保存用户选择。 */
bool kx_config_save(const struct kx_config *config, const char *path);
