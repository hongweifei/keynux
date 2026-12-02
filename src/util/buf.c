#include "util/buf.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool reserve(struct kx_buf *buf, size_t extra) {
	if (extra > SIZE_MAX - buf->length - 1) {
		return false;
	}
	size_t needed = buf->length + extra + 1;
	if (needed <= buf->capacity) {
		return true;
	}
	size_t capacity = buf->capacity == 0 ? 512 : buf->capacity;
	while (capacity < needed) {
		if (capacity > SIZE_MAX / 2) {
			capacity = needed;
			break;
		}
		capacity *= 2;
	}
	char *data = realloc(buf->data, capacity);
	if (data == NULL) {
		return false;
	}
	buf->data = data;
	buf->capacity = capacity;
	return true;
}

void kx_buf_free(struct kx_buf *buf) {
	if (buf == NULL) {
		return;
	}
	free(buf->data);
	buf->data = NULL;
	buf->length = 0;
	buf->capacity = 0;
}

char *kx_buf_take(struct kx_buf *buf) {
	if (buf == NULL) {
		return NULL;
	}
	char *data = buf->data;
	buf->data = NULL;
	buf->length = 0;
	buf->capacity = 0;
	return data;
}

bool kx_buf_add_raw(struct kx_buf *buf, const char *text, size_t length) {
	if (!reserve(buf, length)) {
		return false;
	}
	memcpy(buf->data + buf->length, text, length);
	buf->length += length;
	buf->data[buf->length] = '\0';
	return true;
}

bool kx_buf_add(struct kx_buf *buf, const char *text) {
	return kx_buf_add_raw(buf, text, strlen(text));
}

bool kx_buf_add_char(struct kx_buf *buf, char value) {
	return kx_buf_add_raw(buf, &value, 1);
}

bool kx_buf_addf(struct kx_buf *buf, const char *format, ...) {
	va_list args;
	va_list copy;
	va_start(args, format);
	va_copy(copy, args);
	int needed = vsnprintf(NULL, 0, format, args);
	va_end(args);
	if (needed < 0) {
		va_end(copy);
		return false;
	}
	if (!reserve(buf, (size_t)needed)) {
		va_end(copy);
		return false;
	}
	vsnprintf(buf->data + buf->length, buf->capacity - buf->length, format,
		copy);
	va_end(copy);
	buf->length += (size_t)needed;
	return true;
}

bool kx_buf_add_json_string(struct kx_buf *buf, const char *text) {
	if (!kx_buf_add_char(buf, '"')) {
		return false;
	}
	if (text != NULL) {
		for (const unsigned char *cursor = (const unsigned char *)text;
				*cursor != '\0'; cursor++) {
			const char *escape = NULL;
			char unicode[7];
			switch (*cursor) {
			case '"': escape = "\\\""; break;
			case '\\': escape = "\\\\"; break;
			case '\b': escape = "\\b"; break;
			case '\f': escape = "\\f"; break;
			case '\n': escape = "\\n"; break;
			case '\r': escape = "\\r"; break;
			case '\t': escape = "\\t"; break;
			default:
				if (*cursor < 0x20) {
					snprintf(unicode, sizeof(unicode), "\\u%04x",
						*cursor);
					escape = unicode;
				}
				break;
			}
			if (escape != NULL) {
				if (!kx_buf_add(buf, escape)) {
					return false;
				}
			} else if (!kx_buf_add_char(buf, (char)*cursor)) {
				return false;
			}
		}
	}
	return kx_buf_add_char(buf, '"');
}
