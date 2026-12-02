/* 界面公共设施：配色、标签、哈希与屏幕切换。 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <lvgl.h>

#define KX_COLOR_BG 0x0a101b
#define KX_COLOR_BAR_BG 0x0d1420
#define KX_COLOR_PANEL 0x121c2c
#define KX_COLOR_PANEL_2 0x172338
#define KX_COLOR_LINE 0x26344a
#define KX_COLOR_TEXT 0xf2f6fc
#define KX_COLOR_MUTED 0x91a0b8
#define KX_COLOR_ACCENT 0x5b9cff
#define KX_COLOR_OK 0x6ee7b7
#define KX_COLOR_WARN 0xf6c177
#define KX_COLOR_DANGER 0xff6b6b
#define KX_COLOR_GAME 0x6ee7b7

#define KX_UI_HASH_SEED 1469598103934665603ull

lv_obj_t *kx_ui_label(lv_obj_t *parent, const char *text, lv_font_t *font,
	uint32_t color);

uint64_t kx_ui_hash_bytes(uint64_t hash, const void *data, size_t length);

void kx_ui_load_screen(lv_display_t *display, lv_obj_t *screen);

uint64_t kx_ui_now_ms(void);

void kx_ui_first_glyph(const char *text, char out[8]);
