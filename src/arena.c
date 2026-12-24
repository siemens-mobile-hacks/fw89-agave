// SPDX-License-Identifier: MIT
// The renderer is a single-owner library. Keep all of its allocations in one
// list so a failed parse can discard the entire page, even inside C++ code.
#include "browser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define LIMIT (6u * 1024 * 1024)
struct block {
	struct block *prev, *next;
	size_t len;
	unsigned pad;
};
static struct block *head;
static size_t total, peak;
jmp_buf escape;
void ag_abort(void) {
	longjmp(escape, 1);
}
void ag_assert(void) {
	ag_abort();
}
void *ag_malloc(size_t len) {
	if (len > LIMIT - total || sizeof(struct block) > LIMIT - total - len)
		ag_abort();
	struct block *p = malloc(sizeof(*p) + len);
	if (!p)
		ag_abort();
	total += len + sizeof(*p);
	if (total > peak)
		peak = total;
	p->prev = NULL;
	p->next = head;
	p->len = len;
	if (head)
		head->prev = p;
	head = p;
	return p + 1;
}
size_t ag_size(void *ptr) {
	return ptr ? ((struct block *)ptr)[-1].len : 0;
}
void ag_free(void *ptr) {
	if (!ptr)
		return;
	struct block *p = (struct block *)ptr - 1;
	if (p->next)
		p->next->prev = p->prev;
	if (p->prev)
		p->prev->next = p->next;
	else
		head = p->next;
	total -= sizeof(*p) + p->len;
	free(p);
}
void *ag_realloc(void *ptr, size_t n) {
	if (!n) {
		ag_free(ptr);
		return NULL;
	}
	void *q = ag_malloc(n);
	if (ptr) {
		size_t old = ag_size(ptr);
		memcpy(q, ptr, n < old ? n : old);
		ag_free(ptr);
	}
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
	while (head)
		ag_free(head + 1);
	if (initial) {
		memcpy(ag_data, initial, ag_data_end - ag_data);
		memset(ag_bss, 0, ag_bss_end - ag_bss);
		free(initial);
		initial = NULL;
	}
	peak = 0;
}
void engine_begin(void) {
	initial = malloc(ag_data_end - ag_data);
	if (!initial)
		ag_abort();
	memcpy(initial, ag_data, ag_data_end - ag_data);
	for (void (**f)(void) = ag_init; f < ag_end; f++)
		(*f)();
}
