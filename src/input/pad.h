/* 手柄 evdev 后端内部接口。 */
#pragma once

#include <stdbool.h>

#include "keynux/input.h"

struct kx_input;

void kx_pad_init(struct kx_input *input);
void kx_pad_destroy(struct kx_input *input);
void kx_pad_set_grab(struct kx_input *input, bool grab);
void kx_input_handle_button(struct kx_input *input, enum kx_btn btn,
	bool pressed);
void kx_input_update_stick(struct kx_input *input, int axis, int value,
	int minimum, int maximum);
