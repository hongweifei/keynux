#include "ui/ui_kit.h"

#include <string.h>
#include <time.h>

lv_obj_t *kx_ui_label(lv_obj_t *parent, const char *text, lv_font_t *font,
		uint32_t color) {
	lv_obj_t *item = lv_label_create(parent);
	lv_label_set_text(item, text);
	lv_obj_set_style_text_font(item, font, 0);
	lv_obj_set_style_text_color(item, lv_color_hex(color), 0);
	return item;
}

uint64_t kx_ui_hash_bytes(uint64_t hash, const void *data, size_t length) {
	const unsigned char *bytes = data;
	for (size_t i = 0; i < length; i++) {
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

void kx_ui_load_screen(lv_display_t *display, lv_obj_t *screen) {
	lv_display_t *previous = lv_display_get_default();
	lv_display_set_default(display);
	lv_screen_load(screen);
	lv_display_set_default(previous);
}

uint64_t kx_ui_now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

void kx_ui_first_glyph(const char *text, char out[8]) {
	memset(out, 0, 8);
	if (text == NULL || text[0] == '\0') {
		return;
	}
	unsigned char c = (unsigned char)text[0];
	size_t length = 1;
	if ((c & 0xe0) == 0xc0) {
		length = 2;
	} else if ((c & 0xf0) == 0xe0) {
		length = 3;
	} else if ((c & 0xf8) == 0xf0) {
		length = 4;
	}
	memcpy(out, text, length);
}
