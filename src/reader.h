// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Both displays fit at most 32 caption rows. Keep only the visible text and
// sparse wrap positions so a long unbroken paragraph is cheap to page back.
#define READER_ROWS 32
struct reader {
	size_t length, top, end, rows;
	int width;
	uint8_t advances[128];
	uint8_t anchors[512];
	char page[READER_ROWS * 128 + 1];
};
void reader_open(struct reader *, const char *, int width);
void reader_layout(struct reader *, const char *, int height);
bool reader_move(struct reader *, const char *, int direction, bool page);
