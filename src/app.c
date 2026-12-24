// SPDX-License-Identifier: MIT
#include <fw89/fw89.h>
#include <fw89/package.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net.h"
#ifdef AGAVE_LIVE_TEST
#include "../test/live.h"
#endif

enum list_type {
	MARKS,
	RECENT,
	PICTURES,
	FILES
};
struct ui {
	enum list_type list;
	unsigned downloads, index[MAX_LINKS];
#ifdef AGAVE_POPULAR
	int tens;
#endif
	fw89_app *app;
	fw89_screen *screen;
	struct page *p;
	bool downloading;
	struct fetch_progress transfer;
	uint32_t started;
	fw89_el file, phase, bar, amount, rate, eta;
	bool busy, reading, ticking, paused, overlay, deferred;
	unsigned idle, editing;
	struct fw89_key queued;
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
static void size_text(char *buf, uint32_t bytes) {
	unsigned unit = 0;
	static const char *units[] = {"B", "KiB", "MiB", "GiB"};
	uint32_t scale = 1;
	while (bytes / scale >= 1024 && unit < 3) {
		scale *= 1024;
		unit++;
	}
	unsigned n = bytes / scale;
	if (unit && n < 10)
		snprintf(buf, 16, "%u.%u %s", n, (unsigned)((uint64_t)(bytes % scale) * 10 / scale),
		        units[unit]);
	else
		snprintf(buf, 16, "%u %s", n, units[unit]);
}

static void transfer_update(struct ui *u) {
	fw89_screen *s = u->screen;
	const struct fetch_progress *f = &u->transfer;
	char got[16], total[16], rate[16], detail[48], label[40];
	unsigned percent = 0;
	size_text(got, f->bytes);
	if (f->total) {
		percent = f->bytes >= f->total ? 100 : (uint64_t)f->bytes * 100 / f->total;
		size_text(total, f->total);
		snprintf(detail, sizeof(detail), "%s / %s", got, total);
	} else {
		snprintf(detail, sizeof(detail), "%s received", got);
	}
	fw89_el_set_text(s, u->amount, detail);
	fw89_el_set_value(s, u->bar, percent);
	fw89_el_set_hidden(s, u->bar, !f->total);
	if (*f->filename)
		fw89_el_set_text(s, u->file, f->filename);

	uint32_t elapsed = page_ms() - u->started;
	unsigned speed = elapsed >= 500 ? (uint64_t)f->bytes * 1000 / elapsed : 0;
	if (u->p->cancel)
		strcpy(label, "Cancelling");
	else if (percent == 100 || f->finished)
		strcpy(label, "Saving");
	else if (f->total)
		snprintf(label, sizeof(label), "%u%%", percent);
	else if (f->bytes)
		snprintf(label, sizeof(label), "Receiving%.*s", (int)(elapsed / 400 % 4), "...");
	else
		snprintf(label, sizeof(label), "%.39s", u->caption);
	fw89_el_set_text(s, u->phase, label);
	detail[0] = 0;
	if (speed) {
		size_text(rate, speed);
		snprintf(detail, sizeof(detail), "%s/s", rate);
	}
	fw89_el_set_text(s, u->rate, detail);
	detail[0] = 0;
	if (speed && f->total > f->bytes) {
		unsigned left = 1 + (f->total - f->bytes - 1) / speed;
		if (left >= 3600)
			snprintf(detail, sizeof(detail), "%u h %u min left", left / 3600, left / 60 % 60);
		else
			snprintf(detail, sizeof(detail), "%u:%02u left", left / 60, left % 60);
	}
	fw89_el_set_text(s, u->eta, detail);
}

static void transfer_build(fw89_screen *s, struct ui *u) {
	fw89_screen_style(s, 0);
	fw89_title(s, "Download");
	bool large = u->p->h >= 220;
	fw89_panel(s, FW89_GAP_0);
	fw89_el box = fw89_el_box(
	        s, FW89_EL_ROOT, FW89_EL_FILL | FW89_EL_CENTER, large ? FW89_GAP_M : FW89_GAP_XS);
	if (large)
		fw89_el_icon(s, box, 0, FW89_ICON_FOLDER_OPEN, FW89_ICONSIZE_HERO, FW89_C_ACCENT);
	u->file = fw89_el_text(
	        s, box, FW89_EL_CENTER | FW89_EL_DATA, FW89_TEXT_BODY_STRONG, FW89_C_TEXT, "Downloads");
	u->phase = fw89_el_text(s, box, FW89_EL_CENTER, large ? FW89_TEXT_TITLE : FW89_TEXT_BODY_STRONG,
	        FW89_C_ACCENT, "");
	u->bar = fw89_el_bar(s, box, FW89_EL_FILL, 0, 0, 100);
	u->amount = fw89_el_text(s, box, FW89_EL_CENTER, FW89_TEXT_CAPTION, FW89_C_TEXT, "");
	u->rate = fw89_el_text(s, box, FW89_EL_CENTER, FW89_TEXT_CAPTION, FW89_C_TEXT2, "");
	u->eta = fw89_el_text(s, box, FW89_EL_CENTER, FW89_TEXT_CAPTION, FW89_C_TEXT2, "");
	fw89_softkeys(s, NULL, 0, "Cancel");
	transfer_update(u);
}

static void build(fw89_screen *s) {
	struct ui *u = state(s);
	struct page *p = u->p;
	u->overlay = false;
	if (u->downloading) {
		transfer_build(s, u);
		return;
	}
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
	p->offer = false;
	p->loaded = false;
	p->cancel = false;
	p->status[0] = 0;
	u->busy = true;
	if (cmd == DOWNLOAD) {
		u->downloading = true;
		u->started = page_ms();
		u->transfer = p->transfer = (struct fetch_progress){0};
	}
	u->ticking = cmd == TICK;
	u->idle = 0;
	pthread_cond_signal(&p->ready);
	pthread_mutex_unlock(&p->lock);
	if (cmd == OPEN || cmd == RENDER || cmd == DOWNLOAD || cmd == SAVE_PAGE) {
		snprintf(u->caption, sizeof(u->caption), "%s",
		        cmd == DOWNLOAD ? "Starting"
		        : cmd == OPEN   ? "Opening"
		        : cmd == RENDER ? "Reflowing"
		                        : "Saving");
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
static bool key(fw89_screen *, const struct fw89_key *);
static void confirm_download(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes && !u->busy)
		submit(u, DOWNLOAD, 0, 0);
	else if (!u->busy) {
		snprintf(u->caption, sizeof(u->caption), "%s", u->p->title);
		fw89_screen_rebuild(s);
	}
}
static void poll_page(void *ctx) {
	struct ui *u = ctx;
	struct page *p = u->p;
	if (!u->busy) {
		if (!u->paused && !u->overlay && !u->reading && p->ticks && ++u->idle >= 10)
			submit(u, TICK, 0, 0);
		return;
	}
	pthread_mutex_lock(&p->lock);
	bool done = p->changed;
	bool refresh = done || (*p->status && strcmp(p->status, u->caption));
	if (u->ticking && !done)
		refresh = false;
	if (u->ticking && done && !p->text && !strcmp(p->status, u->caption) &&
	        !memcmp(u->pixels, p->back, p->w * p->h * 2))
		refresh = false;
	if (refresh)
		snprintf(u->caption, sizeof(u->caption), "%s", p->status);
	if (u->downloading && !done) {
		if (!u->transfer.bytes && p->transfer.bytes) {
			u->started = page_ms();
			printf("agave: download started total=%u\n", (unsigned)p->transfer.total);
		}
		u->transfer = p->transfer;
		pthread_mutex_unlock(&p->lock);
		transfer_update(u);
		return;
	}
	if (done) {
		u->downloading = false;
		u->busy = false;
		u->ticking = false;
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
	if (done && !u->busy && p->offer && !u->paused && !u->overlay) {
		struct fw89_dialog d = {.icon = FW89_ICON_GLOBE,
		        .title = "Save to Downloads?",
		        .text = p->requested,
		        .left = "Save",
		        .right = "Cancel",
		        .done = confirm_download};
		u->overlay = true;
		fw89_dialog_show(u->screen, &d);
	}
	if (done && u->deferred) {
		u->deferred = false;
		key(u->screen, &u->queued);
	}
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
	u->overlay = fw89_editor_push(u->app, &def, NULL) != NULL;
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
static bool edited(fw89_screen *s, const char *text, const char **why) {
	struct ui *u = state(s);
	if (u->busy || strlen(text) >= sizeof(u->p->input)) {
		*why = "Cannot edit field";
		return false;
	}
	strcpy(u->p->input, text);
	u->navigation = PUSH;
	submit(u, ACTIVATE, u->editing, 1);
	return true;
}
static void activate(struct ui *u, unsigned i) {
	struct link *l = &u->p->links[i];
	if (!l->kind) {
		open_page(u, l->url, PUSH);
		return;
	}
	if (l->kind == 1) {
		u->navigation = PUSH;
		submit(u, ACTIVATE, i, 0);
		return;
	}
	u->editing = i;
	struct fw89_editor_def def = {
	        .title = l->label, .text = l->value, .ext = "", .max = 255, .done = edited};
	u->overlay = (l->kind == 3 ? fw89_secret_push(u->app, &def, NULL)
	                           : fw89_editor_push(u->app, &def, NULL)) != NULL;
}
static void follow(fw89_screen *s, unsigned i) {
	struct ui *u = state(s);
	fw89_screen_pop(s);
	if (!u->busy && i < (unsigned)u->p->count)
		activate(u, i);
}
static const struct fw89_screen_def links = {
        .id = "links", .build = links_build, .activate = follow};
static void show_links(struct ui *u) {
	if (u->p->count)
		u->overlay = fw89_screen_push(u->app, &links, NULL) != NULL;
	else
		fw89_toast("No links", FW89_ICON_GLOBE);
}
static void download_url(struct ui *u, const char *address) {
	snprintf(u->p->requested, sizeof(u->p->requested), "%s", address);
	submit(u, DOWNLOAD, 0, 0);
}
static bool download_entered(fw89_screen *s, const char *text, const char **why) {
	struct url url;
	if (url_parse(&url, text)) {
		*why = "Enter an HTTP or HTTPS address";
		return false;
	}
	download_url(state(s), text);
	return true;
}
static const char *const list_names[] = {"Bookmarks", "History", "Images", "Download link"};
static unsigned list_count(struct ui *u) {
	struct page *p = u->p;
	if (u->busy)
		return 0;
	switch (u->list) {
		case MARKS:
			return p->library.marks.count;
		case RECENT:
			return p->library.recent.count;
		case PICTURES:
			return p->images.count;
		default:
			return u->downloads;
	}
}
static const char *list_url(struct ui *u, unsigned i) {
	struct page *p = u->p;
	switch (u->list) {
		case MARKS:
			return p->library.marks.urls[i];
		case RECENT:
			return p->library.recent.urls[i];
		case PICTURES:
			return p->images.link[i].url;
		default:
			return p->links[u->index[i]].url;
	}
}
static void library_row(fw89_screen *s, unsigned i, struct fw89_row *out) {
	struct ui *u = state(s);
	if (i >= list_count(u))
		return;
	const char *url = list_url(u, i);
	const char *host = strstr(url, "://");
	out->label = host ? host + 3 : url;
	if (u->list == FILES && *u->p->links[u->index[i]].label)
		out->label = u->p->links[u->index[i]].label;
	out->flags = FW89_ROW_DATA;
}
static void library_build(fw89_screen *s) {
	struct ui *u = state(s);
	fw89_title(s, list_names[u->list]);
	unsigned focus = 0;
	if (u->list == FILES && !u->busy && u->p->focus >= 0) {
		// Form controls are omitted from the download list.
		for (unsigned i = 0; i < u->downloads; i++)
			if (u->index[i] == (unsigned)u->p->focus) {
				focus = i;
				break;
			}
	}
	fw89_list(s, list_count(u), FW89_ROW_SINGLE, library_row, focus);
	fw89_softkeys(s, u->list == FILES ? "Save" : "Open", FW89_ICON_GLOBE, "Back");
}
static void library_follow(fw89_screen *s, unsigned i) {
	struct ui *u = state(s);
	if (i >= list_count(u))
		return;
	char url[URL_MAX + 1];
	strcpy(url, list_url(u, i));
	fw89_screen_pop(s);
	if (u->list == FILES)
		download_url(u, url);
	else
		open_page(u, url, PUSH);
}
static const struct fw89_screen_def library_screen = {
        .id = "library", .build = library_build, .activate = library_follow};
static void show_list(struct ui *u, enum list_type type) {
	u->list = type;
	if (type == FILES) {
		u->downloads = 0;
		for (int i = 0; i < u->p->count; i++)
			if (!u->p->links[i].kind && u->p->links[i].url)
				u->index[u->downloads++] = i;
	}
	printf("agave: list %s count=%u\n", list_names[type], list_count(u));
	if (!list_count(u)) {
		fw89_toast("List is empty", FW89_ICON_GLOBE);
		return;
	}
	u->overlay = fw89_screen_push(u->app, &library_screen, NULL) != NULL;
}
static void confirm_recent(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes && !u->busy) {
		u->depth = 0;
		memset(u->history, 0, sizeof(u->history));
		submit(u, CLEAR_RECENT, 0, 0);
	}
}

static void confirm_clear(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes && !u->busy)
		submit(u, CLEAR, 0, 0);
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
			p->plain = !p->plain;
			break;
		case 4:
			p->script = !p->script;
			fw89_toast(p->script ? "JavaScript on" : "JavaScript off", FW89_ICON_GLOBE);
			break;
		case 5:
			p->resources = !p->resources;
			break;
		case 6:
			open_page(u, u->current, REPLACE);
			return;
		case 7:
			open_page(u, HOME, PUSH);
			return;
		case 9:
			show_list(u, MARKS);
			return;
		case 10:
		case 13:
			if (!*u->current || !strcmp(u->current, HOME)) {
				fw89_toast("Open a page first", FW89_ICON_GLOBE);
				return;
			}
			submit(u, i == 10 ? BOOKMARK : SAVE_PAGE, 0, 0);
			return;
		case 11:
			show_list(u, RECENT);
			return;
		case 12:
			show_list(u, PICTURES);
			return;
		case 14:
			show_list(u, FILES);
			return;
		case 15: {
			struct fw89_editor_def def = {.title = "Download URL",
			        .text = !strcmp(u->current, HOME) ? "" : u->current,
			        .ext = "",
			        .max = URL_MAX,
			        .done = download_entered};
			u->overlay = fw89_editor_push(u->app, &def, NULL) != NULL;
			return;
		}
		case 16: {
			struct fw89_dialog d = {.icon = FW89_ICON_GLOBE,
			        .tone = FW89_TONE_WARN,
			        .title = "Clear history?",
			        .text = "Remove recent addresses and the Back list.",
			        .left = "Clear",
			        .right = "Cancel",
			        .done = confirm_recent};
			u->overlay = true;
			fw89_dialog_show(s, &d);
			return;
		}
		case 17:
			p->site_data = !p->site_data;
			fw89_toast(p->site_data ? "Site data on" : "Site data off", FW89_ICON_GLOBE);
			break;
		case 18: {
			struct fw89_dialog d = {.icon = FW89_ICON_GLOBE,
			        .tone = FW89_TONE_WARN,
			        .title = "Clear site data?",
			        .text = "Delete cookies and local storage for all sites and disable saving.",
			        .left = "Clear",
			        .right = "Cancel",
			        .done = confirm_clear};
			u->overlay = true;
			fw89_dialog_show(s, &d);
		}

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
	state(s)->overlay = false;
	option(s, i);
}
static bool key(fw89_screen *s, const struct fw89_key *k) {
	if (k->type != FW89_KEY_PRESS && k->type != FW89_KEY_REPEAT)
		return false;
	struct ui *u = state(s);
	struct page *p = u->p;
	int d = fw89_key_digit(k), r = k->role;
	u->idle = 0;
	if (u->ticking && k->type == FW89_KEY_PRESS && r != FW89_ROLE_END &&
	        r != FW89_ROLE_APP_SWITCHER) {
		u->queued = *k;
		u->deferred = true;
		return true;
	}
	if (u->busy) {
		if (r == FW89_ROLE_SOFT_RIGHT)
			p->cancel = true;
		return r != FW89_ROLE_END && r != FW89_ROLE_APP_SWITCHER;
	}
	if (k->type == FW89_KEY_PRESS) {
#ifdef AGAVE_POPULAR
		if (d >= 0 && !strcmp(u->current, HOME)) {
			static const char *const urls[] = {
#include "popular.h"
			};
			if (!u->tens) {
				u->tens = d + 1;
			} else {
				unsigned id = (u->tens - 1) * 10 + d;
				u->tens = 0;
				if (id && id <= sizeof(urls) / sizeof(urls[0])) {
					printf("agave: test %u\n", id);
					open_page(u, urls[id - 1], PUSH);
				}
			}
			return true;
		}
#endif
#ifdef AGAVE_LIVE_TEST
		if (d > 0 && d <= 9 && !strcmp(u->current, HOME)) {
			open_page(u, sites[d], PUSH);
			return true;
		}
#endif
		if (r == FW89_ROLE_SOFT_RIGHT) {
			if (!u->depth)
				return false;
			open_page(u, u->history[u->depth - 1], POP);
			return true;
		}
		if (r == FW89_ROLE_SOFT_LEFT) {
			const char *items[] = {"Address", "Links", p->fit ? "Original layout" : "Fit width",
			        u->reading ? (!p->plain             ? "Full text"
			                             : p->shortened ? "Main text"
			                                            : "Show graphics")
			                   : "Text view",
			        p->script ? "Disable JavaScript" : "Enable JavaScript",
			        p->resources ? "Block resources" : "Load resources", "Reload", "Home", "Close",
			        "Bookmarks",
			        collection_find(&p->library.marks, p->address) >= 0 ? "Remove bookmark"
			                                                            : "Add bookmark",
			        "History", "Images",
			        p->picture   ? "Save image"
			        : p->raw     ? "Save text"
			        : p->partial ? "Save partial HTML"
			                     : "Save HTML",
			        "Download link", "Download URL", "Clear history",
			        p->site_data ? "Block site data" : "Allow site data", "Clear site data"};
			u->overlay = true;
			fw89_sheet(s, "Agave", items, sizeof(items) / sizeof(items[0]), 0, menu_option);
			return true;
		}
		if (r == FW89_ROLE_CENTER) {
			if (p->focus >= 0)
				activate(u, p->focus);
			else
				show_links(u);
			return true;
		}
		if (d == 3 && p->focus >= 0 && p->links[p->focus].kind) {
			u->navigation = PUSH;
			submit(u, ACTIVATE, p->focus, 2);
			return true;
		}
		if (d == 0) {
			edit(u);
			return true;
		}
		if (d == 1 || d == 5 || d == 7 || d == 9) {
			option(s, d == 1 ? 14 : d == 5 ? 1 : d == 7 ? 3 : 4);
			return true;
		}
	}
	if (p->picture)
		return false;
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
	p->script = true;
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
static void pause_app(fw89_app *app) {
	struct ui *u = fw89_app_data(app);
	u->paused = true;
}
static void resume_app(fw89_app *app) {
	struct ui *u = fw89_app_data(app);
	u->paused = false;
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
        .pause = pause_app,
        .resume = resume_app,
        .open = launch};
FW89_UI_APP("agave", "1.6", agave_app);
FW89_TITLE("Agave");
