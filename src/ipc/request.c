/* 行式请求的轻量字段读取：只支持单层字符串与整数。 */
#include "ipc/ipc_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool kx_ipc_request_string(const char *json, const char *key, char *out,
		size_t size) {
	char pattern[64];
	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	const char *found = strstr(json, pattern);
	if (found == NULL) {
		return false;
	}
	const char *colon = strchr(found + strlen(pattern), ':');
	if (colon == NULL) {
		return false;
	}
	const char *quote = strchr(colon, '"');
	if (quote == NULL) {
		return false;
	}
	quote++;
	size_t written = 0;
	while (*quote != '\0' && *quote != '"' && written + 1 < size) {
		if (*quote == '\\' && quote[1] != '\0') {
			quote++;
		}
		out[written++] = *quote++;
	}
	out[written] = '\0';
	return true;
}

int kx_ipc_request_int(const char *json, const char *key, int fallback) {
	char pattern[64];
	snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	const char *found = strstr(json, pattern);
	if (found == NULL) {
		return fallback;
	}
	const char *colon = strchr(found + strlen(pattern), ':');
	if (colon == NULL) {
		return fallback;
	}
	return atoi(colon + 1);
}
