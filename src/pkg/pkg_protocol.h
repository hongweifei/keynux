/* Keynux 软件包服务的私有协议与公共工具。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define KX_PKG_DEFAULT_SOCKET "/run/keynux/pkg.sock"
#define KX_PKG_DEFAULT_STATUS "/run/keynux/pkg.status"
#define KX_PKG_DEFAULT_LOG "/var/log/keynux/pkg.log"
#define KX_PKG_DEFAULT_CATALOG "/usr/share/keynux/apps"
#define KX_PKG_MAX_FIELDS 17 /* 命令 + 16 个包名 */

struct kx_pkg_catalog_entry {
	char id[32];
	char name[64];
	char package[64];
	char requires[96];
	char comment[96];
	char category[24];
	int order;
};

/* 包名只允许 Arch 包名常用字符，禁止选项注入与路径片段。 */
bool kx_pkg_name_valid(const char *name);

/* 连接守护进程；失败返回 -1 并设置 errno。 */
int kx_pkg_connect(const char *path);

/* 发送一行请求并读取完整响应。响应由调用方 free。 */
char *kx_pkg_request(const char *path, const char *request);

/* 读取目录中的 .app 清单，返回条目数。 */
int kx_pkg_load_catalog(const char *directory,
	struct kx_pkg_catalog_entry *entries, int capacity);

/* 去掉字段中的制表符与换行，保证行协议可解析。 */
void kx_pkg_clean_field(char *text);
