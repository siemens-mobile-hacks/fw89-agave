// SPDX-License-Identifier: MIT
#include "reader.h"
#include <fw89/ui.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

int fw89_text_line(int style) {
	assert(style == FW89_TEXT_CAPTION);
	return 10;
}
int fw89_text_width(int style, const char *s, size_t len) {
	assert(style == FW89_TEXT_CAPTION);
	assert(len == ((unsigned char)*s < 128 ? 1 : 3));
	return len == 1 ? 1 : 2;
}

int main(void) {
	struct reader r = {0};
	const char *short_text = "one two three\n\nfour";
	reader_open(&r, short_text, 7);
	reader_layout(&r, short_text, 40);
	assert(!strcmp(r.page, "one two\nthree\n\nfour"));
	assert(!reader_move(&r, short_text, 1, true));
	assert(!reader_move(&r, short_text, -1, true));

	static char text[20000];
	for (int i = 0; i < 1000; i++)
		sprintf(text + i * 17, "%04d abc 日 day\n", i);
	reader_open(&r, text, 12);
	reader_layout(&r, text, 70);
	assert(!strncmp(r.page, "0000 abc 日\nday\n0001", strlen("0000 abc 日\nday\n0001")));
	for (int i = 0; i < 2; i++) {
		static size_t starts[1024];
		size_t n = 0;
		while (reader_move(&r, text, 1, i)) {
			assert(n < 1024);
			starts[n++] = r.top;
			assert(r.top == (i ? 6 : 3) * n / 2 * 17 + (!i && n % 2 ? 13 : 0));
			reader_layout(&r, text, 70);
		}
		assert(n > 10 && r.end == strlen(text));
		while (n) {
			assert(r.top == starts[--n]);
			assert(reader_move(&r, text, -1, i));
			reader_layout(&r, text, 70);
		}
		assert(!r.top);
	}
	memset(text, 'x', sizeof(text) - 1);
	text[sizeof(text) - 1] = 0;
	reader_open(&r, text, 300);
	reader_layout(&r, text, 320);
	assert(r.end == 127 * READER_ROWS);
	assert(reader_move(&r, text, 1, true));
	size_t top = r.top;
	reader_layout(&r, text, 80);
	assert(r.top == top && r.end == top + 8 * 127);
	assert(reader_move(&r, text, -1, false));
	assert(r.top == top - 3 * 127);
}
