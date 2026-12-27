// SPDX-License-Identifier: MIT
#pragma once
#include "sites.h"
#include "library.h"

#include "html.h"
#include <stdint.h>
#include <pthread.h>
#include <stdatomic.h>
#define MAX_LINKS 192
#define HOME      "agave:home"
enum command {
	IDLE,
	OPEN,
	RENDER,
	RESIZE,
	CLEAR_COOKIES,
	MOVE,
	STEP,
	FOCUS,
	ACTIVATE,
	TICK,
	CLEAR,
	SAVE_PAGE,
	BOOKMARK,
	CLEAR_RECENT
};
struct choice {
	char *label;
	unsigned index;
	bool selected;
};
struct link {
	char *url, *label;
	int x, y, w, h, kind;
	char *value;
	unsigned short first, lines;
	bool image;
	struct choice *choices;
	unsigned choice_count, selected;
};
struct fragment {
	int x, y, w, h;
};
struct asset {
	char *address, *bytes;
	uint16_t *pixels;
	unsigned w, h;
	char mime[48];
	size_t len;
};
struct asset_set {
	struct asset items[12];
	unsigned count, bytes;
};
void forget_assets(struct asset_set *);
enum navigation {
	REPLACE,
	PUSH,
	POP
};
#define BACK_LIMIT 8
struct back_entry {
	struct asset_set *assets;
	char address[URL_MAX + 1];
	char *body;
	size_t len;
	int x, y, focus;
	bool raw, picture;
};
struct page {
	struct asset_set assets;
	enum navigation navigation;
	struct back_entry history[BACK_LIMIT];
	unsigned depth;
	bool cacheable, restored;
	pthread_t worker;
	pthread_mutex_t lock;
	pthread_cond_t ready;
	atomic_bool stop, cancel;
	enum command cmd;
	int w, h, dx, dy, focus, x, y, main_y;
	bool fit, script, inline_images, styles, resources, plain, changed, raw, loaded, shortened;
	uint32_t received, total;
	unsigned resource_no;
	bool failed_post, interrupted;
	char error[URL_MAX + 320];
	char requested[URL_MAX + 1], address[URL_MAX + 1], status[96], title[64];
	uint16_t *back;
	struct link links[MAX_LINKS];
	int count;
	struct fragment fragments[192];
	unsigned fragments_used;
	char *html, *text, *sub;
	size_t len;
	struct url origin;
	struct library library;
	struct html_links images;
	bool picture, partial, offer;
	char extension[12];
	bool site_data, post, submitting, form_ready, form_rejected;
	unsigned ticks;
	char input[1025], body[FORM_MAX + 1];
};
void history_trim(struct page *, bool all);
void history_commit(struct page *, const char *);
bool release_cached_page(void);
bool history_evict(struct page *);
bool focus_visible(struct page *, enum command, int, int, int *, int *);
bool image_ready(void);
void verify_file(const char *path);
int worker_start(struct page *);
void worker_close(struct page *);
void *ag_malloc(size_t);
void ag_free(void *);
size_t engine_peak(void);
void engine_begin(void);
void engine_clear(void);
void ag_abort(void) __attribute__((noreturn));
#include <setjmp.h>
extern jmp_buf escape;
