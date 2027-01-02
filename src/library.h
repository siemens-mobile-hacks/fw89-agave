// SPDX-License-Identifier: MIT
#pragma once
#include "url.h"
#include <stddef.h>
#include <stdint.h>
#include <fw89/fs.h>
#define COLLECTION_MAX 24
#define OUTPUT_MAX     512
#ifndef DOWNLOADS
#define DOWNLOADS "/data/Downloads"
#endif
struct collection {
	unsigned count;
	char urls[COLLECTION_MAX][URL_MAX + 1];
};
struct library {
	struct collection recent, marks;
	bool ready;
};
void library_load(struct library *);
int collection_find(const struct collection *, const char *);
int remember(struct library *, const char *);
int toggle_mark(struct library *, const char *);
int clear_recent(struct library *);
struct output {
	char path[OUTPUT_MAX];
	fw89_file_update *file;
	uint32_t unchecked; // written since the free space was last looked at
};
int output_begin_at(struct output *, const struct url *, const char *extension, const char *folder);
int output_begin(struct output *, const struct url *, const char *extension);
int output_write(struct output *, const void *data, size_t n);
int output_finish(struct output *, int error);
