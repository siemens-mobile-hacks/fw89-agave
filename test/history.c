// SPDX-License-Identifier: MIT
#include "browser.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct page p;
static bool pressure;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) {
	return pressure && n == 512 * 1024 ? NULL : __real_malloc(n);
}

static void push(int id, size_t len) {
	snprintf(p.address, sizeof(p.address), "https://example.com/%d", id);
	p.html = calloc(1, len + 1);
	assert(p.html);
	p.len = len;
	p.navigation = PUSH;
	history_commit(&p, "https://example.com/next");
	assert(!p.html);
}

int main(void) {
	p.cacheable = true;
	push(1, 300000);
	assert(p.history[0].body);
	push(2, 300000);
	assert(!p.history[0].body && p.history[1].body);
	pressure = true;
	history_trim(&p, false);
	assert(!p.history[1].body && p.depth == 2);
	assert(!strcmp(p.history[1].address, "https://example.com/2"));
	pressure = false;
	for (int i = 3; i <= 10; i++)
		push(i, 100);
	assert(p.depth == BACK_LIMIT && !strcmp(p.history[0].address, "https://example.com/3"));
	assert(history_evict(&p) && !p.history[0].body && p.history[1].body);
	p.assets.count = 1;
	p.assets.bytes = 11;
	p.assets.items[0] = (struct asset){.bytes = strdup("png"),
	        .address = strdup("image"),
	        .pixels = calloc(4, 2),
	        .w = 2,
	        .h = 2,
	        .len = 3};
	push(11, 100);
	assert(!p.assets.count && p.history[7].assets->bytes == 3);
	p.navigation = POP;
	history_commit(&p, "https://example.com/11");
	assert(p.depth == 7 && p.assets.count == 1 && !p.assets.items[0].pixels);
	assert(!strcmp(p.assets.items[0].bytes, "png"));
	p.cacheable = false;
	push(12, 100);
	assert(!p.history[7].body && !p.assets.count);
	history_trim(&p, true);
	assert(!history_evict(&p));
}
