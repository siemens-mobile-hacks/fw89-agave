// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
// With complete set, probe the framing without modifying the receive buffer.
// Otherwise compact the chunks in place, retaining a partial final chunk.
static size_t dechunk(char *buf, size_t len, bool *complete) {
	size_t in = 0, out = 0;

	if (complete)
		*complete = false;
	while (in < len) {
		size_t size = 0;
		bool any = false;

		while (in < len) {
			char c = buf[in];
			int v = c >= '0' && c <= '9'   ? c - '0'
			        : c >= 'a' && c <= 'f' ? c - 'a' + 10
			        : c >= 'A' && c <= 'F' ? c - 'A' + 10
			                               : -1;

			if (v < 0)
				break;
			if (size > (SIZE_MAX - (size_t)v) / 16)
				return out;
			size = size * 16 + (size_t)v;
			in++;
			any = true;
		}
		if (!any)
			break;
		while (in < len && buf[in] != '\n')
			in++;
		if (in >= len)
			break;
		in++;
		if (!size) {
			if (complete)
				*complete = true;
			break;
		}
		if (size > len - in) {
			if (!complete)
				memmove(buf + out, buf + in, len - in);
			out += len - in;
			break;
		}
		if (!complete)
			memmove(buf + out, buf + in, size);
		out += size;
		in += size;
		if (len - in >= 2 && buf[in] == '\r' && buf[in + 1] == '\n')
			in += 2;
		else if (in < len && buf[in] == '\n')
			in++;
		else
			break;
	}
	return out;
}
