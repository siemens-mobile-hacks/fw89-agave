// SPDX-License-Identifier: MIT
// The renderer is a single-owner library. Keep all of its allocations in one
// list so a failed parse can discard the entire page, even inside C++ code.
#include "browser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define LIMIT (6u * 1024 * 1024)
// Batch small allocations into mixed-size pages. Freed slots return to
// an exact size class. All backing pages count against the document limit,
// including alignment and unused capacity. Large blocks remain releasable.
#define SMALL      256u
#define PAGE_BYTES 8192u
struct slot {
	size_t len, capacity;
};
struct block {
	struct block *prev, *next;
	struct slot slot;
};
static struct block *head;
static void *bins[SMALL / 8];
static unsigned char *cursor;
static size_t available, total, peak;
jmp_buf escape;
void ag_abort(void) {
	longjmp(escape, 1);
}
void ag_assert(void) {
	ag_abort();
}
static struct block *reserve(size_t len) {
	if (len > LIMIT - total || sizeof(struct block) > LIMIT - total - len)
		return NULL;
	struct block *p = malloc(sizeof(*p) + len);
	while (!p && release_cached_page())
		p = malloc(sizeof(*p) + len);
	if (!p)
		return NULL;
	p->next = head;
	p->prev = NULL;
	if (head)
		head->prev = p;
	head = p;
	p->slot = (struct slot){len, 0};
	total += sizeof(*p) + len;
	if (total > peak)
		peak = total;
	return p;
}
void *ag_malloc(size_t len) {
	if (len <= SMALL) {
		unsigned idx = len ? (len - 1) / 8 : 0;
		size_t cap = (idx + 1) * 8, span = sizeof(struct slot) + cap;
		void *ptr = bins[idx];
		if (ptr) {
			bins[idx] = *(void **)ptr;
			((struct slot *)ptr)[-1].len = len;
			return ptr;
		}
		if (available < span) {
			struct block *page = reserve(PAGE_BYTES);
			if (page) {
				cursor = (unsigned char *)(page + 1);
				available = PAGE_BYTES;
			}
		}
		if (available >= span) {
			struct slot *s = (struct slot *)cursor;
			*s = (struct slot){len, cap};
			cursor += span;
			available -= span;
			return s + 1;
		}
	}
	struct block *b = reserve(len);
	if (!b)
		ag_abort();
	return b + 1;
}
size_t ag_size(void *ptr) {
	return ptr ? ((struct slot *)ptr)[-1].len : 0;
}
void ag_free(void *ptr) {
	if (!ptr)
		return;
	struct slot *s = (struct slot *)ptr - 1;
	if (s->capacity) {
		unsigned idx = s->capacity / 8 - 1;
		*(void **)ptr = bins[idx];
		bins[idx] = ptr;
		return;
	}
	struct block *p = (struct block *)ptr - 1;
	if (p->next)
		p->next->prev = p->prev;
	if (p->prev)
		p->prev->next = p->next;
	else
		head = p->next;
	total -= sizeof(*p) + p->slot.len;
	free(p);
}
void *ag_realloc(void *ptr, size_t n) {
	if (!n) {
		ag_free(ptr);
		return NULL;
	}
	if (!ptr)
		return ag_malloc(n);
	struct slot *s = (struct slot *)ptr - 1;
	if (n == s->len || n <= s->capacity) {
		s->len = n;
		return ptr;
	}
	if (!s->capacity && n > SMALL) {
		size_t base = total - s->len;
		if (n > LIMIT - base)
			ag_abort();
		struct block *p;
		do {
			p = realloc((struct block *)ptr - 1, sizeof(*p) + n);
		} while (!p && release_cached_page());
		if (!p)
			ag_abort();
		if (p->prev)
			p->prev->next = p;
		else
			head = p;
		if (p->next)
			p->next->prev = p;
		p->slot.len = n;
		total = base + n;
		if (total > peak)
			peak = total;
		return p + 1;
	}
	size_t old = s->len;
	void *q = ag_malloc(n);
	memcpy(q, ptr, n < old ? n : old);
	ag_free(ptr);
	return q;
}
void *ag_calloc(size_t n, size_t s) {
	if (n && s > SIZE_MAX / n)
		ag_abort();
	return memset(ag_malloc(n * s), 0, n * s);
}
char *ag_strdup(const char *s) {
	size_t n = strlen(s) + 1;
	return memcpy(ag_malloc(n), s, n);
}
// No renderer object escapes to the UI. Restore every global before reusing
// Agave's singleton registries, including function-static initialization guards.
extern unsigned char ag_bss[], ag_bss_end[], ag_data[], ag_data_end[];
extern void (*ag_init[])(void), (*ag_end[])(void);
static unsigned char *initial;
size_t engine_peak(void) {
	return peak;
}
void engine_clear(void) {
	while (head) {
		struct block *next = head->next;
		free(head);
		head = next;
	}
	memset(bins, 0, sizeof(bins));
	cursor = NULL;
	available = total = 0;
	if (initial) {
		memcpy(ag_data, initial, ag_data_end - ag_data);
		memset(ag_bss, 0, ag_bss_end - ag_bss);
		free(initial);
		initial = NULL;
	}
	peak = 0;
}
void engine_begin(void) {
	do {
		initial = malloc(ag_data_end - ag_data);
	} while (!initial && release_cached_page());
	if (!initial)
		ag_abort();
	memcpy(initial, ag_data, ag_data_end - ag_data);
	for (void (**f)(void) = ag_init; f < ag_end; f++)
		(*f)();
}
