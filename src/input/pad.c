/* 手柄 evdev 后端：设备发现、热插拔、事件解码与抓取。
 *
 * 本文件只处理 Linux 输入设备；按键语义、指针积分与屏幕键盘在 input.c。 */
#include "keynux/core.h"
#include "keynux/input.h"
#include "pad.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <wlr/util/log.h>

#define KX_PAD_RESCAN_MS 2000
#define KX_PAD_INPUT_DIR "/dev/input"

struct kx_pad_device {
	struct wl_list link;
	struct kx_input *input;
	int fd;
	char path[PATH_MAX];
	char name[80];
	struct wl_event_source *source;
	struct input_absinfo abs_x;
	struct input_absinfo abs_y;
	struct input_absinfo abs_hat_x;
	struct input_absinfo abs_hat_y;
	bool has_abs_x;
	bool has_abs_y;
	bool has_hat_x;
	bool has_hat_y;
	int hat_x_state;
	int hat_y_state;
	bool grabbed;
};

static bool button_from_code(uint16_t code, bool swap_xy, enum kx_btn *out) {
	switch (code) {
	case BTN_EAST: *out = KX_BTN_A; return true;
	case BTN_SOUTH: *out = KX_BTN_B; return true;
	/* RG35XX Plus 的实体 X 在上、Y 在左，但内核分别上报 BTN_WEST 与
	 * BTN_NORTH，与设备树标注相反。swap_xy 让按键含义与丝印一致。 */
	case BTN_NORTH:
		*out = swap_xy ? KX_BTN_Y : KX_BTN_X;
		return true;
	case BTN_WEST:
		*out = swap_xy ? KX_BTN_X : KX_BTN_Y;
		return true;
	case BTN_DPAD_UP: *out = KX_BTN_UP; return true;
	case BTN_DPAD_DOWN: *out = KX_BTN_DOWN; return true;
	case BTN_DPAD_LEFT: *out = KX_BTN_LEFT; return true;
	case BTN_DPAD_RIGHT: *out = KX_BTN_RIGHT; return true;
	case BTN_TL: *out = KX_BTN_L1; return true;
	case BTN_TL2: *out = KX_BTN_L2; return true;
	case BTN_TR: *out = KX_BTN_R1; return true;
	case BTN_TR2: *out = KX_BTN_R2; return true;
	case BTN_SELECT: *out = KX_BTN_SELECT; return true;
	case BTN_START: *out = KX_BTN_START; return true;
	case BTN_MODE: *out = KX_BTN_MENU; return true;
	case BTN_THUMBL: *out = KX_BTN_L3; return true;
	case BTN_THUMBR: *out = KX_BTN_R3; return true;
	default: return false;
	}
}

static void grab_device(struct kx_pad_device *device, bool grab) {
	if (device->fd < 0 || device->grabbed == grab) {
		return;
	}
	if (ioctl(device->fd, EVIOCGRAB, grab ? 1 : 0) == 0) {
		device->grabbed = grab;
	} else if (grab) {
		wlr_log(WLR_DEBUG, "抓取 %s 失败: %s", device->path,
			strerror(errno));
	}
}

void kx_pad_set_grab(struct kx_input *input, bool grab) {
	struct kx_pad_device *device;
	wl_list_for_each(device, &input->devices, link) {
		grab_device(device, grab);
	}
}

static int hat_state(int value) {
	return value < 0 ? -1 : value > 0 ? 1 : 0;
}

static void update_hat(struct kx_pad_device *device, int axis, int value,
		bool *has_axis, int *old_state) {
	if (!*has_axis) {
		return;
	}
	int state = hat_state(value);
	if (state == *old_state) {
		return;
	}
	int old = *old_state;
	*old_state = state;

	if (old != 0) {
		enum kx_btn btn = axis == 0
			? (old < 0 ? KX_BTN_LEFT : KX_BTN_RIGHT)
			: (old < 0 ? KX_BTN_UP : KX_BTN_DOWN);
		kx_input_handle_button(device->input, btn, false);
	}
	if (state != 0) {
		enum kx_btn btn = axis == 0
			? (state < 0 ? KX_BTN_LEFT : KX_BTN_RIGHT)
			: (state < 0 ? KX_BTN_UP : KX_BTN_DOWN);
		kx_input_handle_button(device->input, btn, true);
	}
}

static void handle_event(struct kx_pad_device *device,
		struct input_event *event) {
	struct kx_input *input = device->input;
	if (event->type == EV_KEY) {
		enum kx_btn btn;
		if (button_from_code(event->code,
				device->input->server->config.swap_xy, &btn)) {
			kx_input_handle_button(input, btn, event->value != 0);
		}
	} else if (event->type == EV_ABS) {
		if (event->code == ABS_X && device->has_abs_x) {
			kx_input_update_stick(input, 0, event->value,
				device->abs_x.minimum, device->abs_x.maximum);
		} else if (event->code == ABS_Y && device->has_abs_y) {
			kx_input_update_stick(input, 1, event->value,
				device->abs_y.minimum, device->abs_y.maximum);
		} else if (event->code == ABS_HAT0X) {
			update_hat(device, 0, event->value, &device->has_hat_x,
				&device->hat_x_state);
		} else if (event->code == ABS_HAT0Y) {
			update_hat(device, 1, event->value, &device->has_hat_y,
				&device->hat_y_state);
		}
	}
}

static void destroy_device(struct kx_pad_device *device);

static void handle_device_idle(void *data) {
	destroy_device(data);
}

static void remove_device(struct kx_pad_device *device) {
	struct kx_input *input = device->input;
	if (device->source != NULL) {
		wl_event_source_remove(device->source);
		device->source = NULL;
	}
	if (device->fd >= 0) {
		if (device->grabbed) {
			ioctl(device->fd, EVIOCGRAB, 0);
			device->grabbed = false;
		}
		close(device->fd);
		device->fd = -1;
	}
	wl_list_remove(&device->link);
	/* 回调栈内不能释放正在派发的事件源，交给空闲回调回收。 */
	wl_event_loop_add_idle(input->loop, handle_device_idle, device);
}

static int handle_device_readable(int fd, uint32_t mask, void *data) {
	struct kx_pad_device *device = data;
	struct input_event events[64];
	ssize_t count = read(fd, events, sizeof(events));
	if (count < 0) {
		if (errno == EAGAIN || errno == EWOULDBLOCK) {
			return 0;
		}
		wlr_log(WLR_INFO, "手柄 %s 读取失败: %s", device->path,
			strerror(errno));
		remove_device(device);
		return 0;
	}
	if (count == 0) {
		wlr_log(WLR_INFO, "手柄 %s 已断开", device->path);
		remove_device(device);
		return 0;
	}
	size_t parsed = (size_t)count / sizeof(struct input_event);
	for (size_t i = 0; i < parsed; i++) {
		handle_event(device, &events[i]);
	}
	return 0;
}

static bool device_is_gamepad(int fd) {
	unsigned long key_bits[(KEY_MAX / 8 / sizeof(unsigned long)) + 2] = {0};
	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
		return false;
	}
	uint16_t probes[] = {BTN_GAMEPAD, BTN_JOYSTICK, BTN_SOUTH, BTN_EAST,
		BTN_DPAD_UP, BTN_TL, BTN_SELECT, BTN_THUMBL};
	for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
		if (key_bits[probes[i] / (8 * sizeof(unsigned long))] &
				(1ul << (probes[i] % (8 * sizeof(unsigned long))))) {
			return true;
		}
	}
	return false;
}

static void open_device(struct kx_input *input, const char *path) {
	struct kx_pad_device *existing;
	wl_list_for_each(existing, &input->devices, link) {
		if (strcmp(existing->path, path) == 0) {
			return;
		}
	}

	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		return;
	}
	if (!device_is_gamepad(fd)) {
		close(fd);
		return;
	}

	struct kx_pad_device *device = calloc(1, sizeof(*device));
	device->input = input;
	device->fd = fd;
	snprintf(device->path, sizeof(device->path), "%s", path);
	ioctl(fd, EVIOCGNAME(sizeof(device->name)), device->name);
	if (ioctl(fd, EVIOCGABS(ABS_X), &device->abs_x) == 0) {
		device->has_abs_x = device->abs_x.maximum > device->abs_x.minimum;
	}
	if (ioctl(fd, EVIOCGABS(ABS_Y), &device->abs_y) == 0) {
		device->has_abs_y = device->abs_y.maximum > device->abs_y.minimum;
	}
	if (ioctl(fd, EVIOCGABS(ABS_HAT0X), &device->abs_hat_x) == 0) {
		device->has_hat_x = true;
	}
	if (ioctl(fd, EVIOCGABS(ABS_HAT0Y), &device->abs_hat_y) == 0) {
		device->has_hat_y = true;
	}

	struct wl_event_loop *loop = wl_display_get_event_loop(
		input->server->display);
	device->source = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE,
		handle_device_readable, device);
	if (device->source == NULL) {
		wlr_log(WLR_ERROR, "无法监听手柄 %s", path);
		close(fd);
		free(device);
		return;
	}
	wl_list_insert(&input->devices, &device->link);
	if (input->mod_held) {
		grab_device(device, true);
	}
	wlr_log(WLR_INFO, "接管手柄 %s (%s)，摇杆 %s，十字帽 %s",
		device->name, path,
		device->has_abs_x && device->has_abs_y ? "有" : "无",
		device->has_hat_x && device->has_hat_y ? "有" : "无");
}

static void scan_devices(struct kx_input *input) {
	DIR *dir = opendir(KX_PAD_INPUT_DIR);
	if (dir != NULL) {
		struct dirent *entry;
		while ((entry = readdir(dir)) != NULL) {
			if (strncmp(entry->d_name, "event", 5) != 0) {
				continue;
			}
			char path[PATH_MAX];
			snprintf(path, sizeof(path), KX_PAD_INPUT_DIR "/%s",
				entry->d_name);
			open_device(input, path);
		}
		closedir(dir);
	}

	struct kx_pad_device *device;
	struct kx_pad_device *tmp;
	wl_list_for_each_safe(device, tmp, &input->devices, link) {
		if (access(device->path, F_OK) != 0) {
			wlr_log(WLR_INFO, "手柄 %s 已移除", device->path);
			remove_device(device);
		}
	}
}

static int handle_input_dir_event(int fd, uint32_t mask, void *data) {
	struct kx_input *input = data;
	char buffer[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	while (read(fd, buffer, sizeof(buffer)) > 0) {
		/* 目录变化的具体条目无关紧要，统一重扫并清理已消失的节点。 */
	}
	scan_devices(input);
	return 0;
}

static void setup_inotify(struct kx_input *input) {
	if (input->input_watch != NULL) {
		return;
	}
	int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd < 0) {
		wlr_log(WLR_DEBUG, "无法创建输入设备监听: %s", strerror(errno));
		return;
	}
	if (inotify_add_watch(fd, KX_PAD_INPUT_DIR, IN_CREATE | IN_DELETE |
			IN_ATTRIB | IN_MOVED_TO | IN_MOVED_FROM) < 0) {
		wlr_log(WLR_DEBUG, "无法监听 %s: %s", KX_PAD_INPUT_DIR,
			strerror(errno));
		close(fd);
		return;
	}
	input->input_watch = wl_event_loop_add_fd(input->loop, fd,
		WL_EVENT_READABLE, handle_input_dir_event, input);
	if (input->input_watch == NULL) {
		close(fd);
		return;
	}
	input->inotify_fd = fd;
}

static void destroy_device(struct kx_pad_device *device) {
	if (device->source != NULL) {
		wl_event_source_remove(device->source);
	}
	if (device->fd >= 0) {
		if (device->grabbed) {
			ioctl(device->fd, EVIOCGRAB, 0);
		}
		close(device->fd);
	}
	if (device->link.next != NULL && device->link.prev != NULL) {
		wl_list_remove(&device->link);
	}
	free(device);
}

static int handle_rescan(void *data) {
	struct kx_input *input = data;
	setup_inotify(input);
	scan_devices(input);
	wl_event_source_timer_update(input->rescan, KX_PAD_RESCAN_MS);
	return 0;
}



void kx_pad_init(struct kx_input *input) {
	input->rescan = wl_event_loop_add_timer(input->loop, handle_rescan, input);
	wl_event_source_timer_update(input->rescan, KX_PAD_RESCAN_MS);
	setup_inotify(input);
	scan_devices(input);
}

void kx_pad_destroy(struct kx_input *input) {
	if (input->rescan != NULL) {
		wl_event_source_remove(input->rescan);
		input->rescan = NULL;
	}
	if (input->input_watch != NULL) {
		wl_event_source_remove(input->input_watch);
		input->input_watch = NULL;
	}
	if (input->inotify_fd >= 0) {
		close(input->inotify_fd);
		input->inotify_fd = -1;
	}
	struct kx_pad_device *device;
	struct kx_pad_device *tmp;
	wl_list_for_each_safe(device, tmp, &input->devices, link) {
		destroy_device(device);
	}
}
