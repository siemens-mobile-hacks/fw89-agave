// SPDX-License-Identifier: MIT
#include "compact.h"
#include <string.h>
#include <strings.h>

static bool boundary(char c) {
	return c == '>' || c == '/' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

// Find the end without interpreting a quoted '>' as markup.
static const char *tag_end(const char *p, const char *end) {
	char quote = 0;
	while (p < end) {
		char c = *p++;
		if (quote) {
			if (c == quote)
				quote = 0;
		} else if (c == '"' || c == '\'')
			quote = c;
		else if (c == '>')
			break;
	}
	return p;
}

static const char *close_tag(const char *p, const char *end, const char *tag, size_t n) {
	while ((p = memchr(p, '<', end - p))) {
		if ((size_t)(end - p) > n + 2 && p[1] == '/' && !strncasecmp(p + 2, tag, n) &&
		        boundary(p[n + 2]))
			return tag_end(p + n + 2, end);
		++p;
	}
	return end;
}

static size_t scan(char *out, const char *html, size_t len, const char **closing) {
	const char *p = html, *end = p + len;
	size_t used = 0;
	while (p < end) {
		const char *start = p;
		if (*p != '<') {
			p = memchr(p, '<', end - p);
			if (!p)
				p = end;
		} else if (end - p >= 4 && !memcmp(p, "<!--", 4)) {
			p += 4;
			while (end - p >= 3 && memcmp(p, "-->", 3))
				p++;
			p = end - p < 3 ? end : p + 3;
			continue;
		} else if (end - p > 1 && ((p[1] >= 'a' && p[1] <= 'z') || (p[1] >= 'A' && p[1] <= 'Z') ||
		                                  p[1] == '/' || p[1] == '!')) {
			const char *name = ++p;
			while (p < end && !boundary(*p))
				++p;
			size_t n = p - name;
			p = tag_end(p, end);
			if (!out && !closing && n == 4 && !strncasecmp(name, "main", 4))
				return start - html;
			if ((n == 6 && !strncasecmp(name, "script", 6)) ||
			        (n == 3 && !strncasecmp(name, "svg", 3)) ||
			        (n == 8 && !strncasecmp(name, "template", 8)) ||
			        (n == 5 && !strncasecmp(name, "style", 5))) {
				if (n != 3 || p - start < 2 || p[-2] != '/')
					p = close_tag(p, end, name, n);
				if (closing && (n == 6 || n == 5) && p == end && p - start > 65536) {
					*closing = n == 6 ? "</script>" : "</style>";
					if (!raw_end(start, p - start, *closing))
						return start - html;
					*closing = NULL;
				}
				// Preserve small inline sheets that contain useful typography.
				if (n != 5 || p - start > 2048)
					continue;
			} else if (n == 8 && !strncasecmp(name, "textarea", 8))
				p = close_tag(p, end, name, n);
		} else
			++p;
		if (out)
			memmove(out + used, start, p - start);
		used += p - start;
	}
	if (!out)
		return len;
	out[used] = 0;
	return used;
}

size_t compact_html(char *out, const char *html, size_t len) {
	return scan(out, html, len, NULL);
}
size_t main_start(const char *html, size_t len) {
	size_t offset = scan(NULL, html, len, NULL);
	return offset < len ? offset : 0;
}
size_t raw_block(const char *html, size_t len, const char **closing) {
	*closing = NULL;
	return scan(NULL, html, len, closing);
}
size_t raw_end(const char *html, size_t len, const char *closing) {
	size_t n = strlen(closing) - 1;
	const char *p = html, *end = html + len;
	while ((p = memchr(p, '<', end - p))) {
		if ((size_t)(end - p) > n && !strncasecmp(p, closing, n) && boundary(p[n])) {
			const char *q = memchr(p + n, '>', end - p - n);
			return q ? (size_t)(q + 1 - html) : 0;
		}
		p++;
	}
	return 0;
}
