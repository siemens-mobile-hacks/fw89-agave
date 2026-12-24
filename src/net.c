// SPDX-License-Identifier: MIT
#include "net.h"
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
static int unpack(struct fetch_result *r) {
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
		z.next_out = (Bytef *)buf;
		z.avail_out = FETCH_MAX;
		int code = inflate(&z, Z_FINISH);
		if (code == Z_STREAM_END || (!z.avail_out && code == Z_BUF_ERROR)) {
			free(r->body);
			r->body = buf;
			r->len = z.total_out;
			buf[r->len] = 0;
			r->truncated |= code != Z_STREAM_END;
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
int download(struct page *p, struct url *u, struct fetch_result *r, bool sub) {
	uint32_t start = page_ms();
	for (int i = 0; i < 6; i++) {
		if (sub && !same_origin(&p->origin, u))
			return -EPERM;
		if (p->cancel || p->stop)
			return -ECANCELED;
		int err = 0;
		fetch *f = fetch_start(u, 80, &err);
		if (!f)
			return err ? err : -ENOMEM;
		struct fetch_progress state;
		do {
			if (p->cancel || p->stop || (sub && page_ms() - start > 15000)) {
				fetch_cancel(f);
				fetch_finish(f, r);
				return -ECANCELED;
			}
			fetch_get(f, &state);
			if (!sub) {
				static const char *steps[] = {
				        "Resolving", "Connecting", "Securing", "Requesting", "Loading"};
				if (state.bytes)
					status(p, "Loading %lu KB", (unsigned long)(state.bytes / 1024));
				else
					status(p, "%s", steps[state.state]);
			}
			if (!state.finished)
				usleep(50000);
		} while (!state.finished);
		err = fetch_finish(f, r);
		if (err)
			return err;
		if (r->status < 300 || r->status >= 400)
			return unpack(r);
		struct url next;
		if (!r->location[0] || r->location_long || url_join(&next, u, r->location) < 0)
			return -EINVAL;
		if (u->https && !next.https)
			return -EPERM;
		*u = next;
		free(r->body);
		memset(r, 0, sizeof(*r));
	}
	return -ELOOP;
}
