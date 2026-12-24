// SPDX-License-Identifier: MIT
#include <stdlib.h>
int lre_check_stack_overflow(void *ctx, size_t n) {
	return n > 8192;
}
void *lre_realloc(void *ctx, void *p, size_t n) {
	if (!n) {
		free(p);
		return NULL;
	}
	return realloc(p, n);
}
