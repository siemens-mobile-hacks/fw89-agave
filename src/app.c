// SPDX-License-Identifier: MIT
#include <fw89/fw89.h>
#include <fw89/package.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "browser.h"

struct ui {
	fw89_app *app;
	fw89_screen *screen;
	struct page *p;
	bool busy, reading;
	enum navigation {
		REPLACE,
		PUSH,
		POP
	} navigation;
	char current[URL_MAX + 1], history[8][URL_MAX + 1], caption[96], pending[URL_MAX + 1];
	unsigned depth;
	uint16_t *pixels;
	size_t start, end;
	char chunk[4097];
};
static struct ui *state(fw89_screen *s) {
	return fw89_app_data(fw89_screen_app(s));
}
static void build(fw89_screen *s) {
	struct ui *u = state(s);
	struct page *p = u->p;
	fw89_screen_style(s, FW89_SCREEN_NO_PAD);
	fw89_title_data(s, u->caption);
	if (!p->w)
		fw89_panel_area(s, &p->w, &p->h);
	if (u->reading)
		fw89_textview(s, u->chunk);
	else if (u->pixels)
		fw89_el_image(s, fw89_panel(s, FW89_GAP_0), 0, u->pixels, p->w, p->h, p->w);
	else
		fw89_empty(s, FW89_ICON_GLOBE, "Agave", NULL);
	fw89_softkeys(s, u->busy ? NULL : "Options", u->busy ? 0 : FW89_ICON_GLOBE,
	        u->busy    ? "Stop"
	        : u->depth ? "Back"
	                   : "Exit");
}
static void chunk(struct ui *u, size_t start) {
	const char *t = u->p->text;
	size_t n = strnlen(t + start, 4097);
	if (n > 4096) {
		n = 4096;
		while (n && ((unsigned char)t[start + n] & 192) == 128)
			n--;
	}
	u->start = start;
	u->end = start + n;
	memcpy(u->chunk, t + start, n);
	u->chunk[n] = 0;
}
static void submit(struct ui *u, enum command cmd, int dx, int dy) {
	struct page *p = u->p;
	if (u->busy)
		return;
	pthread_mutex_lock(&p->lock);
	p->dx = dx;
	p->dy = dy;
	p->cmd = cmd;
	p->changed = false;
	p->loaded = false;
	p->cancel = false;
	p->status[0] = 0;
	u->busy = true;
	pthread_cond_signal(&p->ready);
	pthread_mutex_unlock(&p->lock);
	if (cmd == OPEN || cmd == RENDER) {
		snprintf(u->caption, sizeof(u->caption), "%s", cmd == OPEN ? "Opening" : "Reflowing");
		fw89_screen_rebuild(u->screen);
	}
}
static void open_page(struct ui *u, const char *address, enum navigation navigation) {
	if (!address || !*address)
		return;
	if (u->busy) {
		snprintf(u->pending, sizeof(u->pending), "%s", address);
		u->p->cancel = true;
		return;
	}
	u->navigation = navigation;
	snprintf(u->p->requested, sizeof(u->p->requested), "%s", address);
	submit(u, OPEN, 0, 0);
}
static void poll_page(void *ctx) {
	struct ui *u = ctx;
	struct page *p = u->p;
	if (!u->busy)
		return;
	pthread_mutex_lock(&p->lock);
	bool done = p->changed;
	bool refresh = done || (*p->status && strcmp(p->status, u->caption));
	if (refresh)
		snprintf(u->caption, sizeof(u->caption), "%s", p->status);
	if (done) {
		u->busy = false;
		u->reading = p->text != NULL;
		if (u->reading)
			chunk(u, 0);
		else
			memcpy(u->pixels, p->back, p->w * p->h * 2);
		if (p->loaded) {
			if (u->navigation == POP)
				u->depth--;
			if (u->navigation == PUSH && *u->current && strcmp(u->current, p->address)) {
				if (u->depth == 8) {
					memmove(u->history, u->history + 1, 7 * sizeof(u->history[0]));
					u->depth--;
				}
				strcpy(u->history[u->depth++], u->current);
			}
			strcpy(u->current, p->address);
		}
	}
	pthread_mutex_unlock(&p->lock);
	if (done && *u->pending) {
		open_page(u, u->pending, PUSH);
		u->pending[0] = 0;
	} else if (refresh)
		fw89_screen_rebuild(u->screen);
}
static bool entered(fw89_screen *s, const char *text, const char **why) {
	struct url url;
	if (url_parse(&url, text)) {
		*why = "Enter an HTTP or HTTPS address";
		return false;
	}
	struct ui *u = state(s);
	char buf[URL_MAX + 8];
	url_text(&url, buf, sizeof(buf));
	if (strlen(buf) > URL_MAX) {
		*why = "Address too long";
		return false;
	}
	open_page(u, buf, PUSH);
	return true;
}
static void edit(struct ui *u) {
	struct fw89_editor_def def = {.title = "Address",
	        .text = !strcmp(u->current, HOME) ? "" : u->current,
	        .ext = "",
	        .max = URL_MAX,
	        .done = entered};
	fw89_editor_push(u->app, &def, NULL);
}
static void row(fw89_screen *s, unsigned i, struct fw89_row *out) {
	struct ui *u = state(s);
	out->label = u->busy || i >= (unsigned)u->p->count ? "" : u->p->links[i].label;
	out->flags = FW89_ROW_DATA;
}
static void links_build(fw89_screen *s) {
	fw89_title(s, "Links");
	fw89_list(s, state(s)->busy ? 0 : state(s)->p->count, FW89_ROW_SINGLE, row, 0);
	fw89_softkeys(s, "Open", FW89_ICON_GLOBE, "Back");
}
static void follow(fw89_screen *s, unsigned i) {
	struct ui *u = state(s);
	fw89_screen_pop(s);
	if (!u->busy && i < (unsigned)u->p->count)
		open_page(u, u->p->links[i].url, PUSH);
}
static const struct fw89_screen_def links = {
        .id = "links", .build = links_build, .activate = follow};
static void show_links(struct ui *u) {
	if (u->p->count)
		fw89_screen_push(u->app, &links, NULL);
	else
		fw89_toast("No links", FW89_ICON_GLOBE);
}
static void option(fw89_screen *s, int i) {
	struct ui *u = state(s);
	struct page *p = u->p;
	if (u->busy)
		return;
	switch (i) {
		case 0:
			edit(u);
			return;
		case 1:
			show_links(u);
			return;
		case 2:
			p->fit = !p->fit;
			p->plain = false;
			fw89_toast(p->fit ? "Fit width" : "Original layout", FW89_ICON_GLOBE);
			break;
		case 3:
			p->plain = !u->reading;
			break;
#ifndef AGAVE_STATIC
		case 4:
			p->script = !p->script;
			fw89_toast(p->script ? "JavaScript on" : "JavaScript off", FW89_ICON_GLOBE);
			break;
#endif
		case 5:
			p->resources = !p->resources;
			break;
		case 6:
			open_page(u, u->current, REPLACE);
			return;
		case 7:
			open_page(u, HOME, PUSH);
			return;
		case 8:
			fw89_app_close(u->app);
			return;
		default:
			return;
	}
	submit(u, RENDER, 0, 0);
}
static void menu_option(fw89_screen *s, int i) {
#ifdef AGAVE_STATIC
	// The smaller build omits the JavaScript menu row.
	if (i >= 4)
		i++;
#endif
	option(s, i);
}
static bool key(fw89_screen *s, const struct fw89_key *k) {
	if (k->type != FW89_KEY_PRESS && k->type != FW89_KEY_REPEAT)
		return false;
	struct ui *u = state(s);
	struct page *p = u->p;
	int d = fw89_key_digit(k), r = k->role;
	if (u->busy) {
		if (r == FW89_ROLE_SOFT_RIGHT)
			p->cancel = true;
		return r != FW89_ROLE_END && r != FW89_ROLE_APP_SWITCHER;
	}
	if (k->type == FW89_KEY_PRESS) {
		if (r == FW89_ROLE_SOFT_RIGHT) {
			if (!u->depth)
				return false;
			open_page(u, u->history[u->depth - 1], POP);
			return true;
		}
		if (r == FW89_ROLE_SOFT_LEFT) {
			const char *items[] = {"Address", "Links", p->fit ? "Original layout" : "Fit width",
			        u->reading ? "Show graphics" : "Text view",
#ifndef AGAVE_STATIC
			        p->script ? "Disable JavaScript" : "Enable JavaScript",
#endif
			        p->resources ? "Block resources" : "Load resources", "Reload", "Home", "Close"};
			fw89_sheet(s, "Agave", items, sizeof(items) / sizeof(items[0]), 0, menu_option);
			return true;
		}
		if (r == FW89_ROLE_CENTER) {
			if (p->focus >= 0)
				open_page(u, p->links[p->focus].url, PUSH);
			else
				show_links(u);
			return true;
		}
		if (d == 0) {
			edit(u);
			return true;
		}
		if (d == 1 || d == 5 || d == 7 || d == 9) {
			option(s, d == 1 ? 2 : d == 5 ? 1 : d == 7 ? 3 : 4);
			return true;
		}
	}
	if (u->reading) {
		if (d == 8 && p->text[u->end])
			chunk(u, u->end);
		else if (d == 2 && u->start) {
			size_t pos = u->start > 4096 ? u->start - 4096 : 0;
			while (((unsigned char)p->text[pos] & 192) == 128)
				pos++;
			chunk(u, pos);
		} else
			return false;
		fw89_screen_rebuild(s);
		return true;
	}
	if (d == 4 || d == 6 || (p->fit && (r == FW89_ROLE_LEFT || r == FW89_ROLE_RIGHT))) {
		submit(u, FOCUS, d == 4 || r == FW89_ROLE_LEFT ? -1 : 1, 0);
		return true;
	}
	int x = r == FW89_ROLE_LEFT ? -48 : r == FW89_ROLE_RIGHT ? 48 : 0;
	int y = r == FW89_ROLE_UP     ? -36
	        : r == FW89_ROLE_DOWN ? 36
	        : d == 2              ? 24 - p->h
	        : d == 8              ? p->h - 24
	                              : 0;
	if (x || y) {
		submit(u, MOVE, x, y);
		return true;
	}
	return false;
}
static const struct fw89_screen_def screen = {.id = "page", .key = key, .build = build};
static int create(fw89_app *app) {
	struct ui *u = calloc(1, sizeof(*u));
	struct page *p = calloc(1, sizeof(*p));
	if (!u || !p) {
		free(u);
		free(p);
		return -1;
	}
	u->app = app;
	u->p = p;
	p->fit = true;
	p->focus = -1;
	fw89_app_set_data(app, u);
	strcpy(u->caption, "Agave");
	u->screen = fw89_screen_push(app, &screen, NULL);
	if (!u->screen)
		goto fail;
	if (!p->w) {
		p->w = fw89_ui_size(FW89_SIZE_SCREEN_W);
		p->h = fw89_ui_size(FW89_SIZE_SCREEN_H) - fw89_ui_size(FW89_SIZE_HEADER) -
		       fw89_ui_size(FW89_SIZE_STATUS_BAR) - fw89_ui_size(FW89_SIZE_SOFTKEY_BAR);
	}
	size_t n = p->w * p->h;
	u->pixels = calloc(n, 2);
	p->back = calloc(n, 2);
	if (!u->pixels || !p->back || !fw89_timer_start(app, 100, true, poll_page, u) ||
	        worker_start(p))
		goto fail;
	open_page(u, HOME, REPLACE);
	return 0;
fail:
	free(p->back);
	free(p);
	free(u->pixels);
	free(u);
	fw89_app_set_data(app, NULL);
	return -1;
}
static void destroy(fw89_app *app) {
	struct ui *u = fw89_app_data(app);
	if (!u)
		return;
	worker_close(u->p);
	free(u->pixels);
	free(u);
}
static void launch(fw89_app *app, const char *url) {
	struct url parsed;
	if (url && !url_parse(&parsed, url))
		open_page(fw89_app_data(app), url, PUSH);
}
const struct fw89_app_def agave_app = {.id = "agave",
        .name = "Agave",
        .icon = FW89_ICON_GLOBE,
        .create = create,
        .destroy = destroy,
        .open = launch};
FW89_UI_APP("agave", "1.0", agave_app);
FW89_TITLE("Agave");
