// SPDX-License-Identifier: MIT
#include "net.h"
#include "compact.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static struct fetch_result pack(const char *doc) {
	struct fetch_result r = {.gzip = true, .content_type = "text/html", .body = malloc(FETCH_MAX)};
	assert(r.body);
	z_stream z = {.next_in = (Bytef *)doc,
	        .avail_in = strlen(doc),
	        .next_out = (Bytef *)r.body,
	        .avail_out = FETCH_MAX};
	assert(deflateInit2(&z, 1, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) == Z_OK);
	assert(deflate(&z, Z_FINISH) == Z_STREAM_END);
	r.len = z.total_out;
	assert(deflateEnd(&z) == Z_OK);
	return r;
}

int main(void) {
	char page[] = "<!--<main>--><script>fake</scripture><main></script><style>b{}</"
	              "style><textarea><main></textarea><svg/><main a='>'>real";
	assert(!strcmp(page + main_start(page, strlen(page)), "<main a='>'>real"));
	size_t size = compact_html(page, page, strlen(page));
	assert(size == strlen(page) &&
	        !strcmp(page, "<style>b{}</style><textarea><main></textarea><main a='>'>real"));
	char *doc = malloc(7 * FETCH_MAX + 128);
	assert(doc);
	memset(doc, 'x', 7 * FETCH_MAX);
	memcpy(doc, "head<script>", 12);
	strcpy(doc + FETCH_MAX - 5, "</sCript ><main>ok");
	struct fetch_result r = pack(doc);
	assert(!fetch_unpack(&r) && r.shortened && !r.truncated && !strcmp(r.body, "head<main>ok"));
	free(r.body);
	r = pack(doc);
	strcpy(r.content_type, "text/plain");
	assert(!fetch_unpack(&r) && !r.shortened && r.truncated && r.len == FETCH_MAX &&
	        !memcmp(r.body, doc, r.len));
	free(r.body);
	memset(doc, 'x', 7 * FETCH_MAX);
	memcpy(doc, "head<style>", 11);
	strcpy(doc + 2 * FETCH_MAX, "</style>body");
	r = pack(doc);
	assert(!fetch_unpack(&r) && r.shortened && !strcmp(r.body, "headbody"));
	free(r.body);
	memset(doc + 2 * FETCH_MAX, 'x', 5 * FETCH_MAX);
	strcpy(doc + 7 * FETCH_MAX, "</style>too far");
	r = pack(doc);
	assert(!fetch_unpack(&r) && r.shortened && r.truncated && !strcmp(r.body, "head"));
	free(r.body);
	free(doc);
	r = pack("incomplete");
	r.len--;
	assert(fetch_unpack(&r) < 0);
	r.interrupted = true;
	assert(!fetch_unpack(&r) && r.shortened && r.truncated && !strcmp(r.body, "incomplete"));
	free(r.body);
	r = pack("corrupt");
	r.interrupted = true;
	r.body[r.len - 8] ^= 1;
	assert(fetch_unpack(&r) < 0);
	free(r.body);
}
