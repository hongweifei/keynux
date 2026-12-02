/* 可变文本缓冲区：请求构造、状态序列化与协议负载共用。 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

struct kx_buf {
	char *data;
	size_t length;
	size_t capacity;
};

void kx_buf_free(struct kx_buf *buf);

/* 取出所有权并重置缓冲区；空缓冲区返回 NULL。 */
char *kx_buf_take(struct kx_buf *buf);

bool kx_buf_add_raw(struct kx_buf *buf, const char *text, size_t length);
bool kx_buf_add(struct kx_buf *buf, const char *text);
bool kx_buf_add_char(struct kx_buf *buf, char value);
bool kx_buf_addf(struct kx_buf *buf, const char *format, ...);
bool kx_buf_add_json_string(struct kx_buf *buf, const char *text);
