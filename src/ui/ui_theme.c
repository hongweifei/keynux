#include "ui_internal.h"

#include <stdio.h>
#include <string.h>

lv_font_t *kx_font_body;
lv_font_t *kx_font_small;
lv_font_t *kx_font_title;
lv_font_t *kx_font_hero;
lv_font_t *kx_font_body_hd;
lv_font_t *kx_font_small_hd;
lv_font_t *kx_font_title_hd;
lv_font_t *kx_font_hero_hd;

static lv_font_t *load_font(const char *path, uint32_t size) {
	if (path == NULL || *path == '\0') {
		return NULL;
	}
	lv_font_t *font = lv_freetype_font_create(path,
		LV_FREETYPE_FONT_RENDER_MODE_BITMAP, size,
		LV_FREETYPE_FONT_STYLE_NORMAL);
	if (font == NULL) {
		fprintf(stderr, "keynux-ui: 字体加载失败 %s @%u\n", path, size);
	}
	return font;
}

void kx_theme_init(const char *font_path) {
	static bool initialized;
	if (initialized) {
		return;
	}
	initialized = true;

	lv_freetype_init(0);

	const char *candidates[] = {
		"/usr/share/fonts/keynux/KeynuxSans.otf",
		"/usr/share/fonts/noto/NotoSansCJK-Regular.ttc",
		"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
	};
	const char *path = NULL;
	if (font_path != NULL && font_path[0] != '\0') {
		kx_font_body = load_font(font_path, KX_UI_FONT_BODY);
		if (kx_font_body != NULL) {
			path = font_path;
		}
	}
	for (size_t i = 0; path == NULL &&
			i < sizeof(candidates) / sizeof(candidates[0]); i++) {
		if (font_path != NULL && strcmp(candidates[i], font_path) == 0) {
			continue;
		}
		kx_font_body = load_font(candidates[i], KX_UI_FONT_BODY);
		if (kx_font_body != NULL) {
			path = candidates[i];
		}
	}
	if (path != NULL) {
		kx_font_small = load_font(path, KX_UI_FONT_SMALL);
		kx_font_title = load_font(path, KX_UI_FONT_TITLE);
		kx_font_hero = load_font(path, KX_UI_FONT_HERO);
		kx_font_body_hd = load_font(path, KX_UI_FONT_BODY_HD);
		kx_font_small_hd = load_font(path, KX_UI_FONT_SMALL_HD);
		kx_font_title_hd = load_font(path, KX_UI_FONT_TITLE_HD);
		kx_font_hero_hd = load_font(path, KX_UI_FONT_HERO_HD);
	}

	if (kx_font_body == NULL) kx_font_body = (lv_font_t *)&lv_font_montserrat_16;
	if (kx_font_small == NULL) kx_font_small = (lv_font_t *)&lv_font_montserrat_14;
	if (kx_font_title == NULL) kx_font_title = kx_font_body;
	if (kx_font_hero == NULL) kx_font_hero = kx_font_title;
	if (kx_font_body_hd == NULL) kx_font_body_hd = kx_font_body;
	if (kx_font_small_hd == NULL) kx_font_small_hd = kx_font_small;
	if (kx_font_title_hd == NULL) kx_font_title_hd = kx_font_title;
	if (kx_font_hero_hd == NULL) kx_font_hero_hd = kx_font_hero;
}

void kx_theme_finish(void) {
	/* LVGL 进程退出时统一释放；单次会话无需逐字释放 FreeType 字体。 */
}
