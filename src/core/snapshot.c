/* 截图：把当前场景渲染到一块离屏缓冲并写成 PPM。
 *
 * 用途是调试与文档：真机通过串口、无头通过自动化脚本都能取到合成结果。
 * 仅支持共享内存缓冲（pixman 与 DRM 下的 shm 路径）；dmabuf 输出会返回失败。
 */
#include "keynux/core.h"

#include "keynux/output.h"

#include <drm_fourcc.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wlr/render/drm_format_set.h>
#include <wlr/render/swapchain.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

static bool screenshot_scene_output(struct kx_server *server,
		struct wlr_scene_output *scene_output, const char *path) {
	if (scene_output == NULL) {
		wlr_log(WLR_ERROR, "截图失败：没有可用输出");
		return false;
	}

	struct wlr_output *output = scene_output->output;
	int width = output->width;
	int height = output->height;
	if (width <= 0 || height <= 0) {
		wlr_log(WLR_ERROR, "截图失败：输出尺寸为零");
		return false;
	}

	const struct wlr_drm_format_set *formats =
		wlr_renderer_get_texture_formats(server->renderer,
			WLR_BUFFER_CAP_DMABUF);
	struct wlr_drm_format fallback = { .format = DRM_FORMAT_ARGB8888 };
	const struct wlr_drm_format *format = formats != NULL
		? wlr_drm_format_set_get(formats, DRM_FORMAT_ARGB8888) : NULL;
	if (format == NULL) {
		/* pixman 与共享内存分配器接受无修饰符的格式描述 */
		format = &fallback;
	}

	struct wlr_swapchain *swapchain = wlr_swapchain_create(server->allocator,
		width, height, format);
	if (swapchain == NULL) {
		wlr_log(WLR_ERROR, "截图失败：无法创建交换链");
		return false;
	}

	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);

	struct wlr_scene_output_state_options options = {
		.swapchain = swapchain,
	};
	bool rendered = wlr_scene_output_build_state(scene_output, &state,
		&options);
	if (!rendered || state.buffer == NULL) {
		wlr_log(WLR_ERROR, "截图失败：场景渲染未产出缓冲");
		wlr_output_state_finish(&state);
		wlr_swapchain_destroy(swapchain);
		return false;
	}

	struct wlr_shm_attributes attribs;
	if (!wlr_buffer_get_shm(state.buffer, &attribs)) {
		wlr_log(WLR_ERROR, "截图失败：缓冲不是共享内存");
		wlr_output_state_finish(&state);
		wlr_swapchain_destroy(swapchain);
		return false;
	}

	size_t length = (size_t)attribs.stride * attribs.height;
	void *data = mmap(NULL, length, PROT_READ, MAP_SHARED, attribs.fd,
		attribs.offset);
	if (data == MAP_FAILED) {
		wlr_log_errno(WLR_ERROR, "截图失败：映射缓冲");
		wlr_output_state_finish(&state);
		wlr_swapchain_destroy(swapchain);
		return false;
	}

	FILE *file = fopen(path, "wb");
	if (file == NULL) {
		wlr_log_errno(WLR_ERROR, "截图失败：无法写入 %s", path);
		munmap(data, length);
		wlr_output_state_finish(&state);
		wlr_swapchain_destroy(swapchain);
		return false;
	}

	fprintf(file, "P6\n%d %d\n255\n", attribs.width, attribs.height);
	const uint8_t *bytes = data;
	for (int y = 0; y < attribs.height; y++) {
		const uint8_t *row = bytes + (size_t)y * attribs.stride;
		for (int x = 0; x < attribs.width; x++) {
			/* 缓冲为 ARGB8888 小端布局：B G R A */
			uint8_t pixel[3] = { row[x * 4 + 2], row[x * 4 + 1],
				row[x * 4] };
			if (fwrite(pixel, 1, 3, file) != 3) {
				wlr_log_errno(WLR_ERROR, "截图失败：写入像素");
				fclose(file);
				remove(path);
				munmap(data, length);
				wlr_output_state_finish(&state);
				wlr_swapchain_destroy(swapchain);
				return false;
			}
		}
	}

	fclose(file);
	munmap(data, length);
	wlr_output_state_finish(&state);
	wlr_swapchain_destroy(swapchain);
	wlr_log(WLR_INFO, "截图已保存到 %s (%dx%d)", path, width, height);
	return true;
}

bool kx_server_screenshot_output(struct kx_server *server,
		struct kx_output *output, const char *path) {
	if (output == NULL) {
		return false;
	}
	return screenshot_scene_output(server, output->scene_output, path);
}

bool kx_server_screenshot(struct kx_server *server, const char *path) {
	return screenshot_scene_output(server, server->primary_scene_output, path);
}
