// SPDX-License-Identifier: MIT
#include "net.h"
#include "compact.h"
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <zlib.h>
static voidpf zalloc_local(voidpf arg, uInt n, uInt s) {
	return calloc(n, s);
}
static void zfree_local(voidpf arg, voidpf p) {
	free(p);
}
// Reuse the space taken by an oversized inline script or sheet. zlib keeps
// the sliding window across calls. A shortened document is reader-only.
static int decode(z_stream *z, char *buf, struct fetch_result *r) {
	size_t kept = 0, start = 0;
	const char *closing = NULL;
	for (;;) {
		z->next_out = (Bytef *)buf + kept;
		size_t span = FETCH_MAX - kept;
		size_t left = 6u * FETCH_MAX - z->total_out;
		if (span > left)
			span = left;
		z->avail_out = span;
		int code = inflate(z, Z_NO_FLUSH);
		kept += span - z->avail_out;
		if (code != Z_STREAM_END && code != Z_OK)
			return -EIO;
		if (closing) {
			size_t n = raw_end(buf + start, kept - start, closing);
			if (n) {
				kept -= n;
				memmove(buf + start, buf + start + n, kept - start);
				closing = NULL;
			} else {
				// Preserve a closing delimiter split across output windows.
				size_t tail = 64; // Include whitespace before the closing angle bracket.
				if (kept - start > tail) {
					memmove(buf + start, buf + kept - tail, tail);
					kept = start + tail;
				}
			}
		}
		if (code == Z_STREAM_END)
			break;
		if (z->total_out >= 6u * FETCH_MAX) {
			r->truncated = true;
			break;
		}
		if (kept == FETCH_MAX) {
			if (!strncasecmp(r->content_type, "text/html", 9))
				start = raw_block(buf, kept, &closing);
			if (!closing) {
				r->truncated = true;
				break;
			}
			r->shortened = true;
			size_t tail = 64; // Include whitespace before the closing angle bracket.
			memmove(buf + start, buf + kept - tail, tail);
			kept = start + tail;
		}
		if (!z->avail_in) {
			// Never accept a decoder error (including a bad gzip CRC). A
			// well-formed prefix can only be shown by the text reader.
			if (r->interrupted && kept) {
				r->shortened = r->truncated = true;
				break;
			}
			return -EIO;
		}
	}
	r->len = closing ? start : kept;
	return 0;
}
int fetch_unpack(struct fetch_result *r) {
	if (r->unsupported)
		return -ENOTSUP;
	if (!r->gzip)
		return 0;
	z_stream z = {.zalloc = zalloc_local, .zfree = zfree_local};
	if (inflateInit2(&z, 31) != Z_OK)
		return -ENOMEM;
	char *buf = malloc(FETCH_MAX + 1);
	int err = -ENOMEM;
	if (buf) {
		z.next_in = (Bytef *)r->body;
		z.avail_in = r->len;
		if (!decode(&z, buf, r)) {
			free(r->body);
			r->body = buf;

			buf[r->len] = 0;
			char *small = realloc(buf, r->len + 1);
			if (small)
				r->body = small;

			err = 0;
		} else {
			free(buf);
			err = -EIO;
		}
	}
	inflateEnd(&z);
	return err;
}
static bool same_origin(struct url *a, struct url *b) {
	return a->https == b->https && url_port(a) == url_port(b) && !strcasecmp(a->host, b->host);
}
static int request(struct page *p, const struct url *u, struct fetch_result *r,
        const char *post, const char *cookies, bool sub, bool retried, uint32_t start,
        uint32_t resource_budget_ms, int i) {
	int err = 0;
	fetch *f = fetch_start(u, post, cookies,
	        sub || p->post ? RESOURCE_REQUEST : PAGE_REQUEST, NULL, 80, &err);
	if (!f)
		return err ? err : -ENOMEM;
	struct fetch_progress state;
	do {
		if (p->cancel || p->stop || (sub && page_ms() - start >= resource_budget_ms)) {
			fetch_cancel(f);
			fetch_finish(f, r);
			return -ECANCELED;
		}
		fetch_wait(f, &state);
		static const char *const steps[] = {"Looking up host", "Connecting", "TLS handshake",
		        "Sending request", "Waiting for reply"};
		char label[48];
		bool body = state.bytes || state.total;
		const char *step =
		        post && state.state == FETCH_SENDING ? "Sending form" : steps[state.state];
		if (sub)
			snprintf(label, sizeof(label), "Resource %u%s%s", p->resource_no, body ? "" : " ",
			        body ? "" : step);
		else if (body)
			strcpy(label, retried ? "Retry: receiving page" : "Receiving page");
		else
			snprintf(label, sizeof(label), "%s%s",
			        retried ? "Retry: "
			        : i     ? "Redirect: "
			                : "",
			        step);
		progress(p, label, state.bytes, state.total);
	} while (!state.finished);
	return fetch_finish(f, r);
}
int download(struct page *p, struct url *u, struct fetch_result *r, uint32_t resource_budget_ms) {
	bool sub = resource_budget_ms != 0;
	uint32_t start = page_ms();
	bool post = !sub && p->post;
	bool retried = false;
	for (int i = 0; i < 6;) {
		// Only anonymous image requests use the separate cross-origin loader.
		if (sub && !same_origin(&p->origin, u))
			return -EPERM;
		if (p->cancel || p->stop)
			return -ECANCELED;
		int err = 0;
		char cookies[1024] = "";
		if (p->site_data)
			sites_header(u, cookies, sizeof(cookies));
		err = request(p, u, r, post ? p->body : NULL, cookies, sub, retried, start,
		        resource_budget_ms, i);
		if (err)
			return err;
		// A peer may close right after the TLS handshake. Retry a single
		// top-level GET only when there was no response at all.
		if (!sub && !p->post && !retried && !r->status && !r->len) {
			retried = true;
			free(r->body);
			memset(r, 0, sizeof(*r));
			continue;
		}
		if (r->interrupted && !sub && !p->post && !retried) {
			// Retain the original wire prefix until the retry succeeds. A
			// dynamic page may change between requests. Never splice bodies.
			retried = true;
			status(p, "Interrupted. Retrying");
			printf("agave: retry after %u bytes\n", (unsigned)r->len);
			struct fetch_result *first = malloc(sizeof(*first));
			if (first) {
				*first = *r;
				memset(r, 0, sizeof(*r));
				// A single same-URL GET. Reuse the ordinary progress and
				// cancel path, without reissuing a POST or a second retry.
				err = request(p, u, r, NULL, cookies, false, true, start, 0, i);
				if ((err == -ETIMEDOUT || err == -EPIPE || err == -ENOTCONN ||
				        err == -ECONNRESET || err == -ECONNREFUSED || err == -ENETUNREACH ||
				        err == -ENOENT || (err == -EIO && !r->tls_error) || (!err && !r->status) ||
				        (r->interrupted && r->len < first->len)) && !p->cancel && !p->stop) {
					free(r->body);
					*r = *first;
					err = 0;
				} else
					free(first->body);
				free(first);
				if (err)
					return err;
			}
		}
		if (p->site_data && !r->interrupted)
			for (unsigned j = 0; j < r->cookie_count; j++)
				sites_set(u, r->cookies[j]);
		if (r->status < 300 || r->status >= 400) {
			if (r->gzip && !r->offer)
				status(p, "Decompressing");
			return r->offer ? 0 : fetch_unpack(r);
		}
		status(p, "Following redirect %d", i + 1);
		struct url next;
		if (!r->location[0] || r->location_long || url_join(&next, u, r->location) < 0)
			return -EINVAL;
		if (u->https && !next.https)
			return -EPERM;
		if (r->status != 307 && r->status != 308)
			post = false;
		if (post && !same_origin(u, &next))
			return -EPERM;
		*u = next;
		i++;
		free(r->body);
		memset(r, 0, sizeof(*r));
	}
	return -ELOOP;
}
