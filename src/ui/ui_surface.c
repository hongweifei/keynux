#include "ui_internal.h"

#include <drm_fourcc.h>
#include <stdlib.h>
#include <string.h>

#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

struct kx_ui_surface {
	int width;
	int height;
	uint32_t *pixels;          /* LVGL 的唯一绘制缓冲，保存完整画面 */
	struct kx_ui_buffer *buffers[2]; /* 场景层双缓冲，提交时复制脏区 */
	struct wlr_scene_buffer *node;
	int front;
	bool visible;
	bool dirty;
	int dirty_x1;
	int dirty_y1;
	int dirty_x2;
	int dirty_y2;
};

struct kx_ui_buffer {
	struct wlr_buffer base;
	uint32_t *pixels;
};

static void buffer_destroy(struct wlr_buffer *buffer) {
	struct kx_ui_buffer *self = wl_container_of(buffer, self, base);
	wlr_buffer_finish(&self->base);
	free(self->pixels);
	free(self);
}

static bool buffer_begin_access(struct wlr_buffer *buffer, uint32_t flags,
		void **data, uint32_t *format, size_t *stride) {
	struct kx_ui_buffer *self = wl_container_of(buffer, self, base);
	*data = self->pixels;
	*format = DRM_FORMAT_ARGB8888;
	*stride = (size_t)self->base.width * sizeof(uint32_t);
	return true;
}

static void buffer_end_access(struct wlr_buffer *buffer) {
	(void)buffer;
}

static const struct wlr_buffer_impl buffer_impl = {
	.destroy = buffer_destroy,
	.begin_data_ptr_access = buffer_begin_access,
	.end_data_ptr_access = buffer_end_access,
};

static struct kx_ui_buffer *create_buffer(int width, int height) {
	struct kx_ui_buffer *buffer = calloc(1, sizeof(*buffer));
	if (buffer == NULL) {
		return NULL;
	}
	wlr_buffer_init(&buffer->base, &buffer_impl, width, height);
	buffer->pixels = calloc((size_t)width * (size_t)height, sizeof(uint32_t));
	if (buffer->pixels == NULL) {
		wlr_buffer_drop(&buffer->base);
		return NULL;
	}
	return buffer;
}

static void mark_dirty(struct kx_ui_surface *surface,
		int x1, int y1, int x2, int y2) {
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= surface->width) x2 = surface->width - 1;
	if (y2 >= surface->height) y2 = surface->height - 1;
	if (x1 > x2 || y1 > y2) {
		return;
	}
	if (!surface->dirty) {
		surface->dirty = true;
		surface->dirty_x1 = x1;
		surface->dirty_y1 = y1;
		surface->dirty_x2 = x2;
		surface->dirty_y2 = y2;
		return;
	}
	if (x1 < surface->dirty_x1) surface->dirty_x1 = x1;
	if (y1 < surface->dirty_y1) surface->dirty_y1 = y1;
	if (x2 > surface->dirty_x2) surface->dirty_x2 = x2;
	if (y2 > surface->dirty_y2) surface->dirty_y2 = y2;
}

struct kx_ui_surface *kx_ui_surface_create(struct wlr_scene_tree *tree,
		int width, int height, int x, int y) {
	if (width <= 0 || height <= 0) {
		return NULL;
	}
	struct kx_ui_surface *surface = calloc(1, sizeof(*surface));
	if (surface == NULL) {
		return NULL;
	}
	surface->width = width;
	surface->height = height;
	surface->pixels = calloc((size_t)width * (size_t)height,
		sizeof(uint32_t));
	if (surface->pixels == NULL) {
		free(surface);
		return NULL;
	}
	surface->buffers[0] = create_buffer(width, height);
	surface->buffers[1] = create_buffer(width, height);
	if (surface->buffers[0] == NULL || surface->buffers[1] == NULL) {
		goto fail;
	}
	surface->node = wlr_scene_buffer_create(tree, NULL);
	if (surface->node == NULL) {
		goto fail;
	}
	wlr_scene_buffer_set_buffer(surface->node, &surface->buffers[0]->base);
	wlr_scene_node_set_position(&surface->node->node, x, y);
	surface->visible = true;
	return surface;

fail:
	if (surface->buffers[0] != NULL) wlr_buffer_drop(&surface->buffers[0]->base);
	if (surface->buffers[1] != NULL) wlr_buffer_drop(&surface->buffers[1]->base);
	free(surface->pixels);
	free(surface);
	return NULL;
}

void kx_ui_surface_destroy(struct kx_ui_surface *surface) {
	if (surface == NULL) {
		return;
	}
	if (surface->node != NULL) {
		wlr_scene_node_destroy(&surface->node->node);
	}
	if (surface->buffers[0] != NULL) wlr_buffer_drop(&surface->buffers[0]->base);
	if (surface->buffers[1] != NULL) wlr_buffer_drop(&surface->buffers[1]->base);
	free(surface->pixels);
	free(surface);
}

void kx_ui_surface_damage(struct kx_ui_surface *surface,
		int x1, int y1, int x2, int y2) {
	if (surface == NULL) {
		return;
	}
	mark_dirty(surface, x1, y1, x2, y2);
}

void kx_ui_surface_commit(struct kx_ui_surface *surface) {
	if (surface == NULL || surface->node == NULL || !surface->dirty) {
		return;
	}
	if (!surface->visible) {
		surface->dirty = false;
		return;
	}
	size_t row_bytes = (size_t)(surface->dirty_x2 - surface->dirty_x1 + 1) *
		sizeof(uint32_t);
	size_t offset = (size_t)surface->dirty_y1 * surface->width +
		surface->dirty_x1;
	size_t stride = (size_t)surface->width;
	for (int i = 0; i < 2; i++) {
		struct kx_ui_buffer *buffer = surface->buffers[i];
		for (int y = surface->dirty_y1; y <= surface->dirty_y2; y++) {
			memcpy(buffer->pixels + offset, surface->pixels + offset,
				row_bytes);
			offset += stride;
		}
		offset = (size_t)surface->dirty_y1 * surface->width +
			surface->dirty_x1;
	}

	int next = surface->front ^ 1;
	wlr_scene_buffer_set_buffer(surface->node,
		&surface->buffers[next]->base);
	surface->front = next;
	surface->dirty = false;
}

uint32_t *kx_ui_surface_pixels(struct kx_ui_surface *surface) {
	return surface != NULL ? surface->pixels : NULL;
}

void kx_ui_surface_set_visible(struct kx_ui_surface *surface, bool visible) {
	if (surface == NULL || surface->node == NULL) {
		return;
	}
	if (visible && !surface->visible) {
		/* 隐藏期间可能已有新内容，重新显示时整面同步一次。 */
		mark_dirty(surface, 0, 0, surface->width - 1,
			surface->height - 1);
	}
	surface->visible = visible;
	wlr_scene_node_set_enabled(&surface->node->node, visible);
}
