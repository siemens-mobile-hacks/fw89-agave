// SPDX-License-Identifier: MIT
#include <fw89/fw89.h>
#include <fw89/package.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "browser.h"
#include "downloads.h"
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
	fw89_el image;
	fw89_timer *fast;
	bool moving, loading, failed;
	struct meter meter;
	fw89_el stage;
	char step[96];
	struct page *p;
	struct downloads manager;
	bool busy, reading, ticking, paused, overlay, deferred;
	unsigned idle, editing, pressure_ticks;
#ifdef AGAVE_TIMING
	uint32_t submitted;
	bool timing_render;
#endif
	struct fw89_key queued;
	char current[URL_MAX + 1], caption[96], pending[URL_MAX + 1];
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
	u->overlay = false;
	fw89_screen_style(s, FW89_SCREEN_NO_PAD);
	if (u->failed) {
		fw89_title(s, "Page load failed");
		fw89_textview(s, p->error);
		fw89_softkeys(s, p->failed_post ? NULL : "Retry", 0, "Back");
		return;
	}
	fw89_title_data(s, u->loading ? "Agave" : u->caption);
	if (!p->w)
		fw89_panel_area(s, &p->w, &p->h);
	if (u->loading) {
		fw89_el root = fw89_panel(s, FW89_GAP_0);
		int h = p->h - fw89_text_line(FW89_TEXT_CAPTION) - 2 - METER_HEIGHT;
		if (*u->current && !u->reading)
			fw89_el_image(s, root, 0, u->pixels, p->w, h, p->w);
		else {
			fw89_el box = fw89_el_box(s, root, FW89_EL_FILL | FW89_EL_GROW, FW89_GAP_0);
			fw89_el text = fw89_el_text(s, box, FW89_EL_WRAP, FW89_TEXT_BODY, FW89_C_TEXT,
			        u->reading ? u->chunk : "Agave");
			fw89_el_set_lines(s, text, h / fw89_text_line(FW89_TEXT_BODY) - 1);
		}
		u->stage = fw89_el_text(
		        s, root, FW89_EL_CENTER | FW89_EL_COMPACT, FW89_TEXT_CAPTION, FW89_C_TEXT, u->step);
		meter_build(s, &u->meter);
		meter_update(s, &u->meter, 0, 0);
	} else if (u->reading)
		fw89_textview(s, u->chunk);
	else if (u->pixels)
		u->image = fw89_el_image(s, fw89_panel(s, FW89_GAP_0), 0, u->pixels, p->w, p->h, p->w);
	else
		fw89_empty(s, FW89_ICON_GLOBE, "Agave", NULL);
	fw89_softkeys(s, u->busy ? NULL : "Options", u->busy ? 0 : FW89_ICON_GLOBE,
	        u->busy    ? "Stop"
	        : p->depth ? "Back"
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
static void poll_page(void *);
static void quick_poll(void *ctx) {
	struct ui *u = ctx;
	// Progress and downloads continue on the regular 100 ms timer.
	pthread_mutex_lock(&u->p->lock);
	bool done = u->p->changed;
	pthread_mutex_unlock(&u->p->lock);
	if (done && u->busy)
		poll_page(u);
}
static void submit(struct ui *u, enum command cmd, int dx, int dy) {
	struct page *p = u->p;
	if (u->busy)
		return;
#ifdef AGAVE_TIMING
	u->timing_render = cmd == RENDER;
	u->submitted = cmd == FOCUS || cmd == STEP || cmd == MOVE || u->timing_render ? fw89_ms() : 0;
#endif
	int top, bottom;
	if (focus_visible(p, cmd, dx, dy, &top, &bottom)) {
		u->idle = 0;
		snprintf(u->caption, sizeof(u->caption), "%s", p->links[p->focus].label);
		fw89_title(u->screen, u->caption);
		if (bottom > top) {
			memcpy(u->pixels + top * p->w, p->back + top * p->w, (bottom - top) * p->w * 2);
			fw89_el_refresh_area(u->screen, u->image, 0, top, p->w, bottom - top);
		}
#ifdef AGAVE_TIMING
		printf("agave: navigation %u ms focus=%d y=%d x=%d links=%d fit=%d js=%d\n",
		        (unsigned)(fw89_ms() - u->submitted), p->focus, p->y, p->x, p->count, p->fit,
		        p->script);
#endif
		return;
	}
	pthread_mutex_lock(&p->lock);
	p->dx = dx;
	p->dy = dy;
	p->cmd = cmd;
	u->moving = cmd == MOVE || cmd == FOCUS || cmd == STEP;
	p->changed = false;
	p->offer = false;
	p->loaded = false;
	p->cancel = false;
	p->status[0] = p->error[0] = 0;
	p->received = p->total = 0;
	u->failed = false;
	u->busy = true;
	u->ticking = cmd == TICK;
	u->idle = 0;
	pthread_cond_signal(&p->ready);
	pthread_mutex_unlock(&p->lock);
	if ((u->moving || cmd == RENDER || cmd == ACTIVATE) && !u->fast)
		u->fast = fw89_timer_start(u->app, u->moving ? 10 : 20, true, quick_poll, u);
	u->loading =
	        cmd == OPEN || cmd == RENDER || cmd == SAVE_PAGE || cmd == ACTIVATE || cmd == CLEAR;
	if (u->loading) {
		strcpy(u->step, cmd == OPEN        ? "Opening page"
		                : cmd == SAVE_PAGE ? "Saving page"
		                : cmd == ACTIVATE  ? "Updating form"
		                                   : "Preparing layout");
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
	u->p->navigation = navigation;
	snprintf(u->p->requested, sizeof(u->p->requested), "%s", address);
	submit(u, OPEN, 0, 0);
}
static bool key(fw89_screen *, const struct fw89_key *);
static void confirm_download(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes && !u->busy)
		downloads_pick(&u->manager, u->p->requested, u->p->site_data);
	else if (!u->busy) {
		snprintf(u->caption, sizeof(u->caption), "%s", u->p->title);
		fw89_screen_rebuild(s);
	}
}
static void regular_poll(void *ctx) {
	struct ui *u = ctx;
	if (!u->busy && ++u->pressure_ticks >= 10) {
		u->pressure_ticks = 0;
		history_trim(u->p, false);
	}
	downloads_poll(&u->manager);
	poll_page(ctx);
}
static void poll_page(void *ctx) {
	struct ui *u = ctx;
	struct page *p = u->p;
	if (!u->busy) {
		if (!u->failed && !u->paused && !u->overlay && !u->manager.list && !u->manager.detail &&
		        !u->reading && (image_ready() || (p->ticks && ++u->idle >= 10)))
			submit(u, TICK, 0, 0);
		return;
	}
	pthread_mutex_lock(&p->lock);
	bool done = p->changed;
	if (u->loading && !done) {
		uint32_t n = p->received, total = p->total;
		if (p->cancel) {
			strcpy(u->step, "Stopping...");
			n = total = 0;
		} else if (total)
			snprintf(u->step, sizeof(u->step), "%.48s  %u%%", p->status,
			        (unsigned)((uint64_t)n * 100 / total));
		else if (n)
			snprintf(u->step, sizeof(u->step), "%.48s  %u %s", p->status,
			        (unsigned)(n < 1024 ? n : n / 1024), n < 1024 ? "B" : "KiB");
		else if (*p->status)
			strcpy(u->step, p->status);
		pthread_mutex_unlock(&p->lock);
		fw89_el_set_text(u->screen, u->stage, u->step);
		meter_update(u->screen, &u->meter, n, total);
		return;
	}
	bool refresh = done || (*p->status && strcmp(p->status, u->caption));
	if ((u->moving || u->ticking) && !done)
		refresh = false;
	bool pixels_only = done && (u->moving || u->ticking) && !p->text;
	bool same_title = pixels_only && !strcmp(p->status, u->caption);
	bool same_frame = pixels_only && u->ticking && !memcmp(u->pixels, p->back, p->w * p->h * 2);
	if (refresh && !(done && *p->error) && !(u->loading && p->cancel && !p->loaded))
		snprintf(u->caption, sizeof(u->caption), "%s", p->status);
	if (done) {
		u->busy = u->loading = false;
		u->failed = *p->error && !p->cancel;
		u->moving = false;
		u->ticking = false;
		if (!u->failed) {
			u->reading = p->text != NULL;
			if (u->reading)
				chunk(u, 0);
			else if (!same_frame)
				memcpy(u->pixels, p->back, p->w * p->h * 2);
		}
		if (p->loaded)
			strcpy(u->current, p->address);
	}
	pthread_mutex_unlock(&p->lock);
	if (done && u->fast) {
		fw89_timer_stop(u->fast);
		u->fast = NULL;
	}
	if (done && *u->pending) {
		open_page(u, u->pending, PUSH);
		u->pending[0] = 0;
	} else if (pixels_only) {
		if (!same_title)
			fw89_title(u->screen, u->caption);
		if (!same_frame)
			fw89_el_refresh(u->screen, u->image);
#ifdef AGAVE_LIVE_TEST
		printf("agave: paint xy=%d,%d\n", p->x, p->y);
#endif
	} else if (refresh)
		fw89_screen_rebuild(u->screen);
#ifdef AGAVE_TIMING
	if (done && u->submitted)
		printf("agave: %s %u ms focus=%d y=%d x=%d links=%d fit=%d js=%d\n",
		        u->timing_render ? "render" : "navigation", (unsigned)(fw89_ms() - u->submitted),
		        p->focus, p->y, p->x, p->count, p->fit, p->script);
#endif
	if (done && !u->busy && p->offer && !u->paused && !u->overlay) {
		struct fw89_dialog d = {.icon = FW89_ICON_GLOBE,
		        .title = "Download file?",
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
	        .text = !strcmp(u->current, HOME) ? "https://" : u->current,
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
	u->p->navigation = PUSH;
	submit(u, ACTIVATE, u->editing, 1);
	return true;
}
static void choice_row(fw89_screen *s, unsigned i, struct fw89_row *out) {
	struct ui *u = state(s);
	struct choice *choice = &u->p->links[u->editing].choices[i];
	out->label = choice->label;
	out->flags = FW89_ROW_DATA;
	out->tail = FW89_TAIL_RADIO;
	out->on = choice->selected;
}
static void choice_build(fw89_screen *s) {
	struct ui *u = state(s);
	struct link *l = &u->p->links[u->editing];
	fw89_title(s, "Select");
	fw89_list(s, l->choice_count, FW89_ROW_SINGLE, choice_row, l->selected);
	fw89_softkeys(s, "Select", FW89_ICON_CHECK, "Back");
	printf("agave: select count=%u selected=%u\n", l->choice_count, l->selected);
}
static void choose(fw89_screen *s, unsigned i) {
	struct ui *u = state(s);
	unsigned index = u->p->links[u->editing].choices[i].index;
	fw89_screen_pop(s);
	u->p->navigation = PUSH;
	submit(u, ACTIVATE, u->editing, 3 + index);
}
static const struct fw89_screen_def choices = {
        .id = "select", .build = choice_build, .activate = choose};
static void activate(struct ui *u, unsigned i) {
	struct link *l = &u->p->links[i];
	if (!l->kind) {
		open_page(u, l->url, PUSH);
		return;
	}
	if (l->kind == 1) {
		u->p->navigation = PUSH;
		submit(u, ACTIVATE, i, 0);
		return;
	}
	u->editing = i;
	if (l->kind == 4) {
		if (l->choice_count)
			u->overlay = fw89_screen_push(u->app, &choices, NULL) != NULL;
		else
			fw89_toast("No available choices", FW89_ICON_GLOBE);
		return;
	}
	struct fw89_editor_def def = {
	        .title = l->label, .text = l->value, .ext = "", .max = 255, .done = edited};
	u->overlay = (l->kind == 3 ? fw89_secret_push(u->app, &def, NULL)
	                           : fw89_prose_push(u->app, &def, NULL)) != NULL;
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
	downloads_pick(&u->manager, address, u->p->site_data);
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
		submit(u, CLEAR_RECENT, 0, 0);
	}
}

static void confirm_clear(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes && !u->busy) {
		downloads_clear_cookies(&u->manager);
		submit(u, CLEAR, 0, 0);
	}
}
static void confirm_exit(fw89_screen *s, bool yes) {
	struct ui *u = state(s);
	u->overlay = false;
	if (yes)
		fw89_app_close(u->app);
}
static void exit_browser(fw89_screen *s) {
	struct ui *u = state(s);
	if (!downloads_pending(&u->manager)) {
		fw89_app_close(u->app);
		return;
	}
	struct fw89_dialog dialog = {.title = "Close Agave?",
	        .text = "Unfinished downloads will be discarded.",
	        .tone = FW89_TONE_WARN,
	        .icon = FW89_ICON_WARNING,
	        .left = "Close",
	        .right = "Stay",
	        .done = confirm_exit};
	u->overlay = true;
	fw89_dialog_show(s, &dialog);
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
		case 8:
			show_list(u, MARKS);
			return;
		case 9:
		case 12:
			if (!*u->current || !strcmp(u->current, HOME)) {
				fw89_toast("Open a page first", FW89_ICON_GLOBE);
				return;
			}
			submit(u, i == 9 ? BOOKMARK : SAVE_PAGE, 0, 0);
			return;
		case 10:
			show_list(u, RECENT);
			return;
		case 11:
			show_list(u, PICTURES);
			return;
		case 13:
			show_list(u, FILES);
			return;
		case 14: {
			struct fw89_editor_def def = {.title = "Download URL",
			        .text = !strcmp(u->current, HOME) ? "https://" : u->current,
			        .ext = "",
			        .max = URL_MAX,
			        .done = download_entered};
			u->overlay = fw89_editor_push(u->app, &def, NULL) != NULL;
			return;
		}
		case 15: {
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
		case 16:
			history_trim(p, true);
			p->cacheable = false;
			p->site_data = !p->site_data;
			if (!p->site_data)
				downloads_clear_cookies(&u->manager);
			fw89_toast(p->site_data ? "Site data on" : "Site data off", FW89_ICON_GLOBE);
			break;
		case 17: {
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
		case 18:
			p->styles = !p->styles;
			break;
		case 19:
			p->inline_images = !p->inline_images;
			break;
		case 20:
			downloads_show(&u->manager);
			return;
		case 21:
			exit_browser(s);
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
	if (((u->ticking && k->type == FW89_KEY_PRESS) || u->moving) && r != FW89_ROLE_END &&
	        r != FW89_ROLE_APP_SWITCHER) {
		if (!u->deferred || k->type == FW89_KEY_PRESS) {
			u->queued = *k;
			u->deferred = true;
			if (u->ticking && !u->fast)
				u->fast = fw89_timer_start(u->app, 10, true, quick_poll, u);
		}
		return true;
	}
	if (u->busy) {
		if (r == FW89_ROLE_SOFT_RIGHT)
			p->cancel = true;
		return r != FW89_ROLE_END && r != FW89_ROLE_APP_SWITCHER;
	}
	if (u->failed) {
		if (k->type == FW89_KEY_PRESS && r == FW89_ROLE_SOFT_RIGHT) {
			u->failed = false;
			fw89_screen_rebuild(s);
			return true;
		}
		if (k->type == FW89_KEY_PRESS && !p->failed_post &&
		        (r == FW89_ROLE_SOFT_LEFT || r == FW89_ROLE_CENTER)) {
			submit(u, OPEN, 0, 0);
			return true;
		}
		return false; // The text view handles scrolling through long addresses.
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
			if (!p->depth) {
				if (!downloads_pending(&u->manager))
					return false;
				exit_browser(s);
				return true;
			}
			open_page(u, p->history[p->depth - 1].address, POP);
			return true;
		}
		if (r == FW89_ROLE_SOFT_LEFT) {
			const char *items[] = {"Address", "Links", p->fit ? "Original layout" : "Fit width",
			        u->reading ? (!p->plain             ? "Full text"
			                             : p->shortened ? "Main text"
			                                            : "Show graphics")
			                   : "Text view",
			        p->script ? "Disable JavaScript" : "Enable JavaScript",
			        p->resources ? "Block JS requests" : "Allow JS requests", "Reload", "Home",
			        "Bookmarks",
			        collection_find(&p->library.marks, p->address) >= 0 ? "Remove bookmark"
			                                                            : "Add bookmark",
			        "History", "Images",
			        p->picture   ? "Save image"
			        : p->raw     ? "Save text"
			        : p->partial ? "Save partial HTML"
			                     : "Save HTML",
			        "Download link", "Download URL", "Clear history",
			        p->site_data ? "Block site data" : "Allow site data", "Clear site data",
			        p->styles ? "Block stylesheets" : "Load stylesheets",
			        p->inline_images ? "Hide page images" : "Show page images", "Downloads", "Exit"};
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
			u->p->navigation = PUSH;
			submit(u, ACTIVATE, p->focus, 2);
			return true;
		}
		if (d == 0) {
			edit(u);
			return true;
		}
		if (d == 1 || d == 5 || d == 7 || d == 9) {
			option(s, d == 1 ? 13 : d == 5 ? 1 : d == 7 ? 3 : 4);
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
	if (p->fit && (r == FW89_ROLE_LEFT || r == FW89_ROLE_RIGHT)) {
		submit(u, MOVE, 0, r == FW89_ROLE_LEFT ? -p->h : p->h);
		return true;
	}
	if (d == 4 || d == 6) {
		submit(u, FOCUS, d == 4 ? -1 : 1, 0);
		return true;
	}
	int x = r == FW89_ROLE_LEFT ? -48 : r == FW89_ROLE_RIGHT ? 48 : 0;
	int y = r == FW89_ROLE_UP     ? -36
	        : r == FW89_ROLE_DOWN ? 36
	        : d == 2              ? 24 - p->h
	        : d == 8              ? p->h - 24
	                              : 0;
	if (x || y) {
		submit(u, r == FW89_ROLE_UP || r == FW89_ROLE_DOWN ? STEP : MOVE, x, y);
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
	u->manager.app = app;
	u->p = p;
	p->fit = true;
	p->script = true;
	p->styles = p->inline_images = true;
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
	p->back = calloc(n + p->w, 2); // One scratch row for upward scrolls.
	if (!u->pixels || !p->back || !fw89_timer_start(app, 100, true, regular_poll, u) ||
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
	downloads_close(&u->manager);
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
FW89_UI_APP("agave", "1.13", agave_app);
FW89_TITLE("Agave");
