// SPDX-License-Identifier: MIT
#include "browser.h"
#include <stdlib.h>
#include <string.h>

#define HISTORY_BYTES (512u * 1024)

void forget_assets(struct asset_set *set) {
	while (set->count) {
		struct asset *a = &set->items[--set->count];
		free(a->address);
		free(a->bytes);
		free(a->pixels);
		a->pixels = NULL;
	}
	set->bytes = 0;
}

static size_t cached_bytes(struct back_entry *entry) {
	return entry->len + 1 + (entry->assets ? sizeof(*entry->assets) + entry->assets->bytes : 0);
}

// The worker owns the stack while busy. The UI can trim it between commands.
// Keep addresses even when the corresponding response has been discarded.
static void discard(struct back_entry *entry) {
	if (entry->assets) {
		forget_assets(entry->assets);
		free(entry->assets);
		entry->assets = NULL;
	}
	free(entry->body);
	entry->body = NULL;
}
static size_t evict_oldest(struct page *p) {
	for (unsigned i = 0; i < p->depth; i++)
		if (p->history[i].body) {
			size_t bytes = cached_bytes(&p->history[i]);
			discard(&p->history[i]);
			return bytes;
		}
	return 0;
}
bool history_evict(struct page *p) {
	return evict_oldest(p) != 0;
}
void history_trim(struct page *p, bool all) {
	size_t bytes = 0;
	for (unsigned i = 0; i < p->depth; i++)
		if (p->history[i].body)
			bytes += cached_bytes(&p->history[i]);
	while (bytes) {
		if (!all && bytes <= HISTORY_BYTES) {
			// The app SDK has no heap statistics. Probe for one contiguous
			// network/inflate buffer without touching or holding the memory.
			void *volatile room = malloc(HISTORY_BYTES);
			if (room) {
				free(room);
				break;
			}
		}
		bytes -= evict_oldest(p);
	}
}

static struct asset_set *save_assets(struct asset_set *set, size_t len) {
	if (!set->count)
		return NULL;
	// Keep downloaded files, but release decoded pixels.
	for (unsigned i = 0; i < set->count; i++) {
		struct asset *a = &set->items[i];
		if (a->pixels) {
			set->bytes -= a->w * a->h * 2;
			free(a->pixels);
			a->pixels = NULL;
		}
	}
	if (len + 1 + sizeof(*set) + set->bytes > HISTORY_BYTES)
		return NULL;
	struct asset_set *saved = malloc(sizeof(*saved));
	if (saved) {
		*saved = *set;
		memset(set, 0, sizeof(*set));
	}
	return saved;
}

// Only commit after a successful load. A failed Back must remain retryable.
void history_commit(struct page *p, const char *next) {
	if (p->navigation == POP && p->depth) {
		struct back_entry *last = &p->history[--p->depth];
		forget_assets(&p->assets);
		if (last->assets) {
			p->assets = *last->assets;
			free(last->assets);
			last->assets = NULL;
		}
		discard(last);
	} else if (p->navigation == PUSH && *p->address && strcmp(p->address, next)) {
		if (p->depth == BACK_LIMIT) {
			discard(p->history);
			memmove(p->history, p->history + 1, --p->depth * sizeof(p->history[0]));
		}
		struct back_entry *e = &p->history[p->depth++];
		*e = (struct back_entry){.len = p->len,
		        .raw = p->raw,
		        .picture = p->picture,
		        .x = p->x,
		        .y = p->y,
		        .focus = p->focus};
		strcpy(e->address, p->address);
		if (p->cacheable && !p->site_data) {
			// Fetch buffers may have substantial unused capacity.
			e->body = realloc(p->html, p->len + 1);
			if (e->body) {
				p->html = NULL;
				e->assets = save_assets(&p->assets, p->len);
			}
		}
	}
	if (p->navigation != POP)
		forget_assets(&p->assets);
	free(p->html);
	p->html = NULL;
	history_trim(p, false);
}
