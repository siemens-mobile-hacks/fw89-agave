/* SPDX-License-Identifier: MIT */
/*
 * One HTTP/1.1 GET or URL-encoded POST on a thread (fetch.c): the app starts it, polls its progress
 * and joins it when done. It resolves, connects, secures (https: the SDK's TLS client, fw89/tls.h),
 * sends the request and retains at most FETCH_MAX body bytes for rendering. Identity-encoded
 * file requests stream to a file. Status, selected headers and errors come back in the result.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fw89/tls.h>

#include "url.h"
#include "sites.h"
#include "library.h"

#define FETCH_MAX         (384u * 1024u) /* body bytes kept; the rest of a longer page is dropped */
#define FETCH_HEADERS_MAX 12288          /* bytes of status line and headers read */
#ifndef FETCH_TIMEOUT_MS
#define FETCH_TIMEOUT_MS 60000 /* without a byte for this long: failed */
#endif
#define FETCH_STACK_SIZE (32 * 1024) /* getaddrinfo, the socket calls and the TLS handshake */

enum fetch_state {
	FETCH_RESOLVING,
	FETCH_CONNECTING,
	FETCH_SECURING,
	FETCH_SENDING,
	FETCH_RECEIVING,
};

struct fetch_progress {
	char filename[96]; /* actual destination basename, including collision suffix */
	uint8_t state;     /* enum fetch_state */
	uint32_t bytes;    /* body bytes so far */
	uint32_t total;    /* Content-Length, 0 for none or chunked */
	bool finished;
};

// The UI only accesses this file state after joining the fetch thread.
struct file_request {
	struct output out;
	char folder[OUTPUT_MAX], validator[128];
	uint32_t offset, total;
};
struct fetch_result {
	char range[64], validator[128];
	char cookies[4][COOKIE_MAX];
	unsigned cookie_count;
	int status;      /* the HTTP status code, 0 when the answer wasn't HTTP */
	char reason[32]; /* the status line's text */
	char location[URL_MAX + 1];
	bool location_long; /* there was one, too long for location, which is empty then */
	char content_type[48];
	uint32_t content_length; /* the header's value, 0 for none */
	bool chunked, has_length, bad_length, attachment, offer;
	char saved[OUTPUT_MAX];
	bool gzip, unsupported, shortened, no_store;
	bool truncated;    /* page limit or incomplete HTTP framing */
	bool interrupted;  /* only for a top-level GET of HTML with a lost connection */
	bool no_body;      /* 1xx, 204, 304 or a HEAD-like answer: nothing to read */
	int err;           /* 0, -ECANCELED, or the errno of the failure */
	uint8_t tls_error; /* enum fw89_tls_error: why TLS refused (0: no TLS reason, the socket's) */
	char tls_text[96]; /* the same in English, for the log (fw89_tls_error_text) */
	char *body;        /* malloc'd, NUL-terminated at len; NULL without one or without memory */
	size_t len;
};

/* Replace the owned body on success. A gzip stream must be complete or
   fill the decoded document budget, except for interrupted reader-only pages. */
int fetch_unpack(struct fetch_result *res);

enum fetch_mode {
	PAGE_REQUEST,
	RESOURCE_REQUEST,
	FILE_REQUEST
};
typedef struct fetch fetch;

/* Starts the request of u on a thread. prio > 0 sets the thread's priority (SCHED_FIFO). NULL with
 *err set on failure. */
fetch *fetch_start(const struct url *u, const char *post, const char *cookies, enum fetch_mode mode,
        struct file_request *file, int prio, int *err);
void fetch_get(fetch *f, struct fetch_progress *out);
void fetch_wait(fetch *f, struct fetch_progress *out);
/* Asks the thread to stop at its next socket call. */
void fetch_cancel(fetch *f);
/* Waits for the thread to end and frees f. Returns res->err (0 on success, -ECANCELED, or the
   errno negated); res gets the answer (res->body is the caller's to free). */
int fetch_finish(fetch *f, struct fetch_result *res);
