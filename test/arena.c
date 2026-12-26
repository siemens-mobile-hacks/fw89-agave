// SPDX-License-Identifier: MIT
// No renderer is linked into this host test. Its global snapshot stays unset.
#include "browser.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

unsigned char ag_bss[1], ag_bss_end[1], ag_data[1], ag_data_end[1];
void (*ag_init[1])(void), (*ag_end[1])(void);
void *ag_calloc(size_t, size_t);
void *ag_realloc(void *, size_t);
size_t ag_size(void *);

bool release_cached_page(void) {
	return false;
}
static void stress(void) {
	unsigned char *slots[128] = {0};
	size_t sizes[128] = {0};
	for (unsigned round = 0; round < 12000; round++) {
		unsigned i = rand() % 128;
		size_t n = rand() % ((round % 5) ? 257 : 8192);
		unsigned char *p = ag_realloc(slots[i], n);
		assert(ag_size(p) == n);
		assert(!((uintptr_t)p % 8));
		for (size_t j = 0; j < n && j < sizes[i]; j++)
			assert(p[j] == (unsigned char)(i + 1));
		if (n)
			memset(p, i + 1, n);
		slots[i] = p;
		sizes[i] = n;
	}
	for (int i = 0; i < 128; i += 2)
		ag_free(slots[i]);
	engine_clear();
	assert(engine_peak() == 0);
}
int main(void) {
	stress();
	if (!setjmp(escape)) {
		for (;;)
			ag_malloc(241);
	}
	assert(engine_peak() <= 6 * 1024 * 1024);
	engine_clear();
	if (!setjmp(escape)) {
		ag_calloc(SIZE_MAX, 2);
		abort();
	}
	engine_clear();
	stress();
}
