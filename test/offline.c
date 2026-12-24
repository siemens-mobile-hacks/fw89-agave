// SPDX-License-Identifier: MIT
#include "net.h"
#include <errno.h>
#include <fw89/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// A three-digit response status immediately followed by gzip-compressed HTML.
int replay_download(struct page *p, struct url *u, struct fetch_result *r, uint32_t budget) {
	static const char *const urls[] = {
#include "popular.h"
	};
	if (budget || p->post)
		return -EPERM;
	char address[URL_MAX + 1];
	url_text(u, address, sizeof(address));
	for (unsigned i = 0; i < sizeof(urls) / sizeof(urls[0]); i++) {
		if (strcmp(address, urls[i]))
			continue;
		char path[64];
		snprintf(path, sizeof(path), "/data/%02u.gz", i + 1);
		int fd = fw89_fs_open(path, NULL, NULL);
		if (fd < 0)
			return -ENOENT;
		char status[4] = {0};
		if (read(fd, status, 3) != 3) {
			close(fd);
			return -EIO;
		}
		r->status = atoi(status);
		strcpy(r->content_type, "text/html");
		r->body = malloc(FETCH_MAX);
		if (!r->body) {
			close(fd);
			return -ENOMEM;
		}
		while (r->len < FETCH_MAX) {
			ssize_t n = read(fd, r->body + r->len, FETCH_MAX - r->len);
			if (n < 0) {
				close(fd);
				return -EIO;
			}
			if (!n)
				break;
			r->len += n;
		}
		close(fd);
		r->gzip = true;
		return fetch_unpack(r);
	}
	return -ENOENT;
}
