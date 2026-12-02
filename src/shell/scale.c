/* 强制缩放：把客户端表面渲染到离屏缓冲，再交给场景按目标尺寸贴图。
 *
 * 说明：wp_viewporter 是客户端驱动协议，合成器只能提供接口，无法代替客户端
 * 修改自身缓冲区的尺寸。让忽视尺寸约束的客户端铺满 640x480 只能在合成器
 * 一侧重采样，这里采用离屏渲染 + 场景缩放实现。
 */
#include "keynux/core.h"

#include "keynux/view.h"

#include <drm_fourcc.h>
#include <math.h>
#include <stdlib.h>

#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

static bool warned_no_format;

static struct wlr_buffer *render_surface(struct kx_server *server,
		struct wlr_texture *texture, int width, int height) {
	const struct wlr_drm_format_set *formats =
		wlr_renderer_get_texture_formats(server->renderer,
			WLR_BUFFER_CAP_DMABUF);
	const struct wlr_drm_format *format = formats != NULL
		? wlr_drm_format_set_get(formats, DRM_FORMAT_ARGB8888) : NULL;
	if (format == NULL) {
		if (!warned_no_format) {
			wlr_log(WLR_ERROR, "渲染器缺少 ARGB8888 支持，缩放退回原生尺寸");
			warned_no_format = true;
		}
		return NULL;
	}

	struct wlr_buffer *buffer = wlr_allocator_create_buffer(server->allocator,
		width, height, format);
	if (buffer == NULL) {
		wlr_log(WLR_ERROR, "离屏缓冲分配失败 (%dx%d)", width, height);
		return NULL;
	}

	struct wlr_render_pass *pass =
		wlr_renderer_begin_buffer_pass(server->renderer, buffer, NULL);
	if (pass == NULL) {
		wlr_buffer_drop(buffer);
		return NULL;
	}

	struct wlr_render_texture_options options = {
		.texture = texture,
		.dst_box = {
			.x = 0,
			.y = 0,
			.width = width,
			.height = height,
		},
		.filter_mode = WLR_SCALE_FILTER_BILINEAR,
		.blend_mode = WLR_RENDER_BLEND_MODE_NONE,
		.transform = WL_OUTPUT_TRANSFORM_NORMAL,
	};
	wlr_render_pass_add_texture(pass, &options);

	if (!wlr_render_pass_submit(pass)) {
		wlr_log(WLR_ERROR, "离屏渲染提交失败");
		wlr_buffer_drop(buffer);
		return NULL;
	}
	return buffer;
}

void kx_view_refresh_scale(struct kx_view *view) {
	struct kx_server *server = view->server;
	if (view->surface == NULL || view->geom.width <= 0 ||
			view->geom.height <= 0) {
		return;
	}

	int src_width = view->surface->current.width;
	int src_height = view->surface->current.height;
	if (src_width <= 0 || src_height <= 0) {
		return;
	}

	struct wlr_texture *texture = wlr_surface_get_texture(view->surface);
	if (texture == NULL) {
		return;
	}

	struct wlr_buffer *buffer = render_surface(server, texture,
		src_width, src_height);
	if (buffer == NULL) {
		kx_view_set_scale_mode(view, KX_SCALE_NATIVE);
		return;
	}

	if (view->scaled == NULL) {
		view->scaled = wlr_scene_buffer_create(view->tree, NULL);
		wlr_scene_buffer_set_filter_mode(view->scaled,
			WLR_SCALE_FILTER_BILINEAR);
	}

	struct wlr_box dst = {0};
	if (view->scale_mode == KX_SCALE_STRETCH) {
		dst.width = view->geom.width;
		dst.height = view->geom.height;
	} else {
		double scale = fmin((double)view->geom.width / src_width,
			(double)view->geom.height / src_height);
		dst.width = (int)(src_width * scale);
		dst.height = (int)(src_height * scale);
		dst.x = (view->geom.width - dst.width) / 2;
		dst.y = (view->geom.height - dst.height) / 2;
	}

	wlr_scene_buffer_set_dest_size(view->scaled, dst.width, dst.height);
	wlr_scene_buffer_set_buffer(view->scaled, buffer);
	wlr_scene_node_set_position(&view->scaled->node, dst.x, dst.y);
	wlr_scene_node_set_enabled(&view->scaled->node, view->active);
	wlr_buffer_drop(buffer);
}

void kx_view_destroy_scale(struct kx_view *view) {
	if (view->scaled != NULL) {
		wlr_scene_node_destroy(&view->scaled->node);
		view->scaled = NULL;
	}
}
