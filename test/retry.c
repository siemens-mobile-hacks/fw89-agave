// SPDX-License-Identifier: MIT
// Exercise the document retry policy with two independent wire bodies.
#include "net.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static struct page page;
static struct url url;
static struct fetch { int count; } stream;
static struct fetch_result reply[2];

uint32_t page_ms(void) { return 0; }
void progress(struct page *p, const char *step, uint32_t bytes, uint32_t total) {}
void status(struct page *p, const char *fmt, ...) {}
void sites_header(const struct url *u, char *out, size_t cap) { abort(); }
void sites_set(const struct url *u, const char *value) { abort(); }

fetch *fetch_start(const struct url *u, const char *post, const char *cookies, enum fetch_mode mode,
        struct file_request *file, int prio, int *err) {
	assert(stream.count < 2 && !file && u == &url);
	assert((post != NULL) == page.post);
	assert(mode == (page.post ? RESOURCE_REQUEST : PAGE_REQUEST));
	return &stream;
}
void fetch_wait(fetch *f, struct fetch_progress *out) {
	*out = (struct fetch_progress){.finished = true};
}
void fetch_cancel(fetch *f) { abort(); }
int fetch_finish(fetch *f, struct fetch_result *out) {
	*out = reply[f->count++];
	out->body = out->body ? strdup(out->body) : NULL;
	return out->err;
}

static void check(int count, int error, const char *text, bool partial) {
	stream.count = 0;
	struct fetch_result result = {0};
	assert(download(&page, &url, &result, 0) == error);
	assert(stream.count == count && result.interrupted == partial);
	if (text)
		assert(result.body && !strcmp(result.body, text));
	free(result.body);
}

int main(void) {
	assert(!url_parse(&url, "https://fw89.test/"));
	reply[0] = (struct fetch_result){.status = 200, .body = "first", .len = 5, .interrupted = true};
	reply[1] = (struct fetch_result){.status = 200, .body = "new", .len = 3};
	check(2, 0, "new", false);
	reply[1].interrupted = true;
	check(2, 0, "first", true);
	reply[1] = (struct fetch_result){.err = -ETIMEDOUT};
	check(2, 0, "first", true);
	reply[1].err = -ECANCELED;
	check(2, -ECANCELED, NULL, false);
	reply[1].err = -EPROTO;
	check(2, -EPROTO, NULL, false);
	page.post = true;
	reply[0] = (struct fetch_result){.err = -ETIMEDOUT};
	check(1, -ETIMEDOUT, NULL, false);
	reply[0] = (struct fetch_result){0};
	check(1, 0, NULL, false);
}
