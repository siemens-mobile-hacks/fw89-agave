// SPDX-License-Identifier: MIT
#include "reader.h"
#include <fw89/ui.h>
#include <string.h>

#define BLOCK 1024

void reader_open(struct reader *r, const char *text, int width) {
	r->top = 0;
	r->length = strlen(text);
	r->width = width;
}

// Break at a space when possible, otherwise before the first glyph that
// doesn't fit. Bound zero-width runs too, without splitting a UTF-8 glyph.
static size_t next_line(struct reader *r, const char *text, size_t start) {
	size_t i = start, space = start;
	int width = 0;
	while (i < r->length) {
		unsigned char c = text[i];
		if (c == '\n')
			return i + 1;
		size_t end = i + 1;
		while (end < r->length && end - i < 4 && (text[end] & 192) == 128)
			end++;
		int advance = c < 128 ? r->advances[c] : 0;
		if (!advance) {
			advance = fw89_text_width(FW89_TEXT_CAPTION, text + i, end - i);
			if (c < 128)
				r->advances[c] = advance;
		}
		if (end - start > 127 || (i > start && width + advance > r->width)) {
			if (c == ' ')
				return i + 1;
			return space > start ? space : i;
		}
		width += advance;
		i = end;
		if (c == ' ')
			space = i;
	}
	return i;
}

static size_t advance_line(struct reader *r, const char *text, size_t pos) {
	size_t next = next_line(r, text, pos);
	// First line start in each KiB. Its distance from the boundary fits in one byte.
	size_t block = next / BLOCK;
	if (block != pos / BLOCK && block < sizeof(r->anchors))
		r->anchors[block] = next % BLOCK;
	return next;
}

void reader_layout(struct reader *r, const char *text, int height) {
	size_t rows = height / fw89_text_line(FW89_TEXT_CAPTION);
	r->rows = rows < 2 ? 2 : rows > READER_ROWS ? READER_ROWS : rows;
	size_t pos = r->top, used = 0;
	for (size_t i = 0; i < r->rows && pos < r->length; i++) {
		size_t next = advance_line(r, text, pos);
		size_t end = next;
		while (end > pos &&
		        (text[end - 1] == '\n' || text[end - 1] == '\r' || text[end - 1] == ' '))
			end--;
		if (i)
			r->page[used++] = '\n';
		memcpy(r->page + used, text + pos, end - pos);
		used += end - pos;
		pos = next;
	}
	r->page[used] = 0;
	r->end = pos;
}

bool reader_move(struct reader *r, const char *text, int direction, bool page) {
	size_t step = page || r->rows <= 3 ? r->rows - 1 : 3;
	if (direction > 0) {
		if (r->end == r->length)
			return false;
		while (step--)
			r->top = advance_line(r, text, r->top);
	} else {
		if (!r->top)
			return false;
		size_t block = r->top / BLOCK;
		if (block >= sizeof(r->anchors))
			block = sizeof(r->anchors) - 1;
		// Replay only as far back as needed to find the preceding wrapped lines.
		size_t previous[READER_ROWS], count;
		do {
			size_t pos = block * BLOCK + r->anchors[block];
			count = 0;
			while (pos < r->top) {
				previous[count++ % step] = pos;
				pos = next_line(r, text, pos);
			}
		} while (count < step && block--);
		r->top = count < step ? 0 : previous[count % step];
	}
	return true;
}
