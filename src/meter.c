// SPDX-License-Identifier: MIT
#include "meter.h"

void meter_build(fw89_screen *s, struct meter *m) {
	int h;
	fw89_panel_area(s, &m->width, &h);
	if (m->width > 320)
		m->width = 320;
	m->left = -1;
	m->id = fw89_el_image(
	        s, FW89_EL_ROOT, FW89_EL_CENTER, m->pixels, m->width, METER_HEIGHT, m->width);
}

void meter_update(fw89_screen *s, struct meter *m, uint32_t received, uint32_t total) {
	int left = 0, right;
	if (total)
		right = received >= total ? m->width : (uint64_t)received * m->width / total;
	else {
		int phase = fw89_ms() / 100 % 24;
		int span = m->width / 4;
		left = (phase <= 12 ? phase : 24 - phase) * (m->width - span) / 12;
		right = left + span;
	}
	if (left == m->left && right == m->right)
		return;
	m->left = left;
	m->right = right;
	uint16_t fill = fw89_rgb565(FW89_C_ACCENT), track = fw89_rgb565(FW89_C_LINE);
	for (int x = 0; x < m->width; x++)
		for (int y = 0; y < METER_HEIGHT; y++)
			m->pixels[y * m->width + x] = x >= left && x < right ? fill : track;
	fw89_el_refresh(s, m->id);
}
