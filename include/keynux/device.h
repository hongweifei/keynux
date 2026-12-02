/* 机型描述：从设备树与 /etc/keynux/devices 选择目标机型的默认参数。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define KX_DEVICE_ID_MAX 32
#define KX_DEVICE_NAME_MAX 64
#define KX_DEVICE_DTB_MAX 96
#define KX_DEVICE_PANEL_MAX 64

struct kx_config;

struct kx_device {
	char id[KX_DEVICE_ID_MAX];
	char name[KX_DEVICE_NAME_MAX];
	char dtb[KX_DEVICE_DTB_MAX];
	char dtb_rev6[KX_DEVICE_DTB_MAX];
	char panel[KX_DEVICE_PANEL_MAX];
	int width;
	int height;
	bool swap_xy;
	bool swap_xy_set;
	bool has_stick;
	bool matched;
	double pointer_deadzone;
	double pointer_curve;
	double pointer_max_speed;
};

/* 读取设备树或 KEYNUX_DEVICE，加载第一个匹配的机型描述。 */
void kx_device_detect(struct kx_device *device);

/* 在系统配置与用户配置之前应用机型默认值。 */
void kx_device_apply_config(const struct kx_device *device,
	struct kx_config *config);
