// SPDX-License-Identifier: MIT
// Included in Picasso's font API unit for access to the RGB565 surface and clip.
extern "C" {
#include <fw89/ui.h>
}

static int phone_style(ps_font *font) {
	// Select the nearest built-in face at the two FW89 screen sizes.
	bool small = fw89_text_line(FW89_TEXT_BODY) <= 16;
	bool body = font->desc.height() >= (small ? 12 : 15);
	bool bold = font->desc.weight() >= FONT_WEIGHT_BOLD;
	return body ? (bold ? FW89_TEXT_BODY_STRONG : FW89_TEXT_BODY)
	            : (bold ? FW89_TEXT_CAPTION_STRONG : FW89_TEXT_CAPTION);
}

// Shared by width calculation and drawing. WebCore passes UTF-16 glyph values.
// The page thread owns this direct-mapped cache, including during engine reset.
static const fw89_glyph &phone_glyph(int style, unsigned c) {
	static struct entry {
		unsigned key;
		fw89_glyph g;
	} cache[128];
	unsigned key = (style + 1u) << 24 | c;
	entry &e = cache[(c ^ (style * 37)) & 127];
	if (e.key != key) {
		e.key = key;
		e.g = {};
		if (c == 0xa0 || c == '\t')
			c = ' ';
		if (c < 32 || (c >= 0x200b && c <= 0x200f) || c == 0xfeff || c == 0x2060)
			return e.g;
		if (!fw89_text_glyph(style, c, &e.g) && !fw89_text_glyph(style, 0xfffd, &e.g))
			fw89_text_glyph(style, '?', &e.g);
	}
	return e.g;
}

extern "C" int ag_face(ps_font *font, int *metrics) {
	int style = phone_style(font);
	if (metrics) {
		const fw89_glyph &g = phone_glyph(style, 'x');
		metrics[0] = g.ascent;
		metrics[1] = g.line;
		metrics[2] = g.h;
		metrics[3] = phone_glyph(style, ' ').advance;
	}
	return style;
}
extern "C" int ag_advance(ps_font *font, unsigned c) {
	return phone_glyph(phone_style(font), c).advance;
}

static uint16_t mix565(uint16_t bg, uint16_t fg, unsigned a) {
	if (a == 255)
		return fg;
	// Interpolate red and blue in parallel, with green in its own lane.
	unsigned f = (fg | (unsigned(fg) << 16)) & 0x07e0f81f;
	unsigned b = (bg | (unsigned(bg) << 16)) & 0x07e0f81f;
	unsigned v = (b + (((f - b) * ((a + 4) >> 3)) >> 5)) & 0x07e0f81f;
	return uint16_t(v | (v >> 16));
}

extern "C" void ag_bitmap_text(ps_context *gc, int style, float x, float y,
        unsigned rgba, unsigned c) {
	ps_canvas *canvas = gc->canvas;
	if (canvas->fmt != COLOR_FORMAT_RGB565)
		return;
	const fw89_glyph &g = phone_glyph(style, c);
	if (!g.w || !g.h)
		return;
	ps_point origin = {x, y};
	int left = 0, top = 0, right = canvas->buffer.width(), bottom = canvas->buffer.height();
	const auto &clip = gc->state->clip;
	if (clip.type == picasso::clip_device) {
		if (clip.rect.x1 > left) left = clip.rect.x1;
		if (clip.rect.y1 > top) top = clip.rect.y1;
		if (clip.rect.x2 < right) right = clip.rect.x2;
		if (clip.rect.y2 < bottom) bottom = clip.rect.y2;
	}
	if (!(origin.x >= left - 256 && origin.x < right + 256 &&
	        origin.y >= top - 256 && origin.y < bottom + 256))
		return;
	int ox = int(origin.x) + g.x, oy = int(origin.y) + g.y;
	if (ox > left) left = ox;
	if (oy > top) top = oy;
	if (ox + g.w < right) right = ox + g.w;
	if (oy + g.h < bottom) bottom = oy + g.h;
	if (left >= right || top >= bottom)
		return;
	uint16_t fg = ((rgba >> 16) & 0xf800) | ((rgba >> 13) & 0x7e0) | ((rgba >> 11) & 31);
	unsigned alpha = unsigned((rgba & 255) * gc->state->alpha);
	for (int row = top; row < bottom; row++) {
		uint16_t *dst = reinterpret_cast<uint16_t *>(canvas->buffer.buffer() +
		        row * canvas->buffer.stride());
		unsigned i = (row - oy) * g.w + left - ox;
		for (int col = left; col < right; col++, i++) {
			unsigned coverage = g.bpp == 1 ? ((g.pixels[i / 8] >> (7 - i % 8)) & 1) * 255
			        : ((g.pixels[i / 2] >> (i % 2 ? 0 : 4)) & 15) * 17;
			if (coverage)
				dst[col] = mix565(dst[col], fg, alpha == 255 ? coverage : coverage * alpha / 255);
		}
	}
}

// Integer translation and a device clip cover normal page backgrounds and
// one-pixel underlines. Leave transformed and translucent paths to Picasso.
extern "C" bool ag_solid(void *context, float x, float y, float w, float h, unsigned rgb) {
	auto gc = static_cast<ps_context *>(context);
	auto canvas = gc->canvas;
	const auto &state = *gc->state;
	const auto &m = state.world_matrix;
	const auto &clip = state.clip;
	if (canvas->fmt != COLOR_FORMAT_RGB565 || state.alpha != 1 || state.shadow.use_shadow ||
	        m.sx() != 1 || m.sy() != 1 || m.shx() || m.shy() || clip.type != picasso::clip_device)
		return false;
	x += m.tx();
	y += m.ty();
	if (!(x > -1e7f && x < 1e7f && y > -1e7f && y < 1e7f && w >= 0 && w < 1e7f &&
	            h >= 0 && h < 1e7f) || x != int(x) || y != int(y) || w != int(w) || h != int(h))
		return false;
	int left = int(x), top = int(y), right = left + int(w), bottom = top + int(h);
	if (left < clip.rect.x1) left = clip.rect.x1;
	if (top < clip.rect.y1) top = clip.rect.y1;
	if (right > clip.rect.x2) right = clip.rect.x2;
	if (bottom > clip.rect.y2) bottom = clip.rect.y2;
	if (left < 0) left = 0;
	if (top < 0) top = 0;
	if (right > int(canvas->buffer.width())) right = canvas->buffer.width();
	if (bottom > int(canvas->buffer.height())) bottom = canvas->buffer.height();
	if (left >= right || top >= bottom)
		return true;
	uint16_t color = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
	for (int row = top; row < bottom; ++row) {
		auto dst = reinterpret_cast<uint16_t *>(canvas->buffer.buffer() +
		        row * canvas->buffer.stride()) + left;
		if (color == 0xffff || !color)
			memset(dst, color & 255, (right - left) * 2);
		else
			for (int col = left; col < right; ++col)
				*dst++ = color;
	}
	return true;
}
