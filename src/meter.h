// SPDX-License-Identifier: MIT
#pragma once
#include <fw89/fw89.h>
#define METER_HEIGHT 4
struct meter {
	fw89_el id;
	int width, left, right;
	uint16_t pixels[320 * METER_HEIGHT];
};
void meter_build(fw89_screen *, struct meter *);
void meter_update(fw89_screen *, struct meter *, uint32_t, uint32_t);
