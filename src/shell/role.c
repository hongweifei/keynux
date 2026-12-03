/* 窗口角色判定：集中维护输入法窗口标识，避免窗口层散落字符串比较。 */
#include "keynux/role.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

static bool contains_token(const char *text, const char *token) {
	if (text == NULL || *text == '\0' || token == NULL || *token == '\0') {
		return false;
	}
	size_t token_length = strlen(token);
	for (const char *cursor = text; *cursor != '\0'; cursor++) {
		size_t index = 0;
		while (index < token_length && cursor[index] != '\0') {
			unsigned char left = (unsigned char)cursor[index];
			unsigned char right = (unsigned char)token[index];
			if (tolower(left) != tolower(right)) {
				break;
			}
			index++;
		}
		if (index == token_length) {
			return true;
		}
	}
	return false;
}

bool kx_role_is_input_method(const char *app_id, const char *title) {
	/* 输入法框架与常见发行版包的 app_id/class。 */
	static const char *const app_tokens[] = {
		"fcitx",
		"org.fcitx",
		"ibus",
		"org.freedesktop.ibus",
		"kimpanel",
		"inputmethod",
		"input-method",
		"sogou",
		"baidu",
		"rime",
		"mozc",
	};
	/* 标题只在窗口没有 app_id/class 时兜底，避免浏览器页面标题
	 * 含 Sogou、Baidu、Rime 等词时被误判为输入法窗口。 */
	static const char *const title_tokens[] = {
		"fcitx",
		"ibus",
		"kimpanel",
		"input method",
		"input-method",
		"mozc",
	};
	for (size_t i = 0; i < sizeof(app_tokens) / sizeof(app_tokens[0]); i++) {
		if (contains_token(app_id, app_tokens[i])) {
			return true;
		}
	}
	if (app_id != NULL && *app_id != '\0') {
		return false;
	}
	for (size_t i = 0; i < sizeof(title_tokens) / sizeof(title_tokens[0]); i++) {
		if (contains_token(title, title_tokens[i])) {
			return true;
		}
	}
	return false;
}
