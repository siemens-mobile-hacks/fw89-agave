// SPDX-License-Identifier: MIT
#include "library.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>

static void load_collection(struct collection *list, const char *name) {
	char path[128];
	if (fw89_fs_app_path("agave", name, path, sizeof(path)))
		return;
	int fd = fw89_fs_open(path, NULL, NULL);
	if (fd < 0)
		return;
	char buf[512], url[URL_MAX + 1];
	size_t used = 0;
	ssize_t n;
	while (list->count < COLLECTION_MAX && (n = read(fd, buf, sizeof(buf))) > 0) {
		for (ssize_t j = 0; j < n && list->count < COLLECTION_MAX; j++) {
			if (buf[j] == '\n') {
				if (used && used <= URL_MAX) {
					url[used] = 0;
					struct url u;
					if (!url_parse(&u, url) && collection_find(list, url) < 0)
						strcpy(list->urls[list->count++], url);
				}
				used = 0;
			} else if (used < URL_MAX && buf[j])
				url[used++] = buf[j];
			else
				used = URL_MAX + 1;
		}
	}
	close(fd);
}
void library_load(struct library *lib) {
	if (lib->ready)
		return;
	load_collection(&lib->recent, "history");
	load_collection(&lib->marks, "bookmarks");
	lib->ready = true;
}
int collection_find(const struct collection *list, const char *url) {
	for (unsigned i = 0; i < list->count; i++)
		if (!strcmp(list->urls[i], url))
			return i;
	return -1;
}
// Publish the new list only after a successful atomic replacement.
static int change(struct collection *list, const char *name, const char *url, bool bookmark) {
	if (url && (strlen(url) > URL_MAX || strpbrk(url, "\r\n")))
		return -EINVAL;
	int index = url ? collection_find(list, url) : -1;
	if (url && !bookmark && index == 0)
		return 0;
	if (url && bookmark && index < 0 && list->count == COLLECTION_MAX)
		return -ENOSPC;
	struct collection *next = calloc(1, sizeof(*next));
	if (!next)
		return -ENOMEM;
	if (url) {
		if (index < 0 || !bookmark)
			strcpy(next->urls[next->count++], url);
		for (unsigned i = 0; i < list->count && next->count < COLLECTION_MAX; i++)
			if ((int)i != index)
				strcpy(next->urls[next->count++], list->urls[i]);
	}
	char path[128];
	int err = fw89_fs_app_path("agave", name, path, sizeof(path));
	if (!err) {
		size_t size = 0;
		char *data = malloc(sizeof(next->urls));
		if (!data)
			err = -ENOMEM;
		else {
			for (unsigned i = 0; i < next->count; i++) {
				size_t len = strlen(next->urls[i]);
				memcpy(data + size, next->urls[i], len);
				size += len;
				data[size++] = '\n';
			}
			err = fw89_fs_replace(path, data, size);
			free(data);
		}
	}
	if (!err)
		*list = *next;
	free(next);
	return err;
}
int remember(struct library *lib, const char *url) {
	return change(&lib->recent, "history", url, false);
}
int clear_recent(struct library *lib) {
	return change(&lib->recent, "history", NULL, false);
}
int toggle_mark(struct library *lib, const char *url) {
	return change(&lib->marks, "bookmarks", url, true);
}

// Derive one safe component from the URL. Never accept a server-supplied path.
int output_begin(struct output *out, const struct url *u, const char *extension) {
	return output_begin_at(out, u, extension, DOWNLOADS);
}
int output_begin_at(
        struct output *out, const struct url *u, const char *extension, const char *folder) {
	if (!strcmp(folder, DOWNLOADS) && mkdir(folder, 0777) < 0 && errno != EEXIST)
		return -errno;
	const char *start = u->path, *end = start + strcspn(start, "?#");
	for (const char *p = start; p < end; p++)
		if (*p == '/')
			start = p + 1;
	bool root = start == end;
	if (root) {
		start = u->host;
		end = start + strlen(start);
	}
	char base[65], ext[14] = "";
	size_t n = 0;
	for (; start < end && n < sizeof(base) - 1; start++) {
		char c = *start;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
		        c == '-' || c == '_' || (c == '.' && n))
			base[n++] = c;
		else
			base[n++] = '_';
	}
	while (n && base[n - 1] == '.')
		n--;
	base[n] = 0;
	char *dot = root ? NULL : strrchr(base, '.');
	if (dot && strlen(dot) < sizeof(ext)) {
		strcpy(ext, dot);
		*dot = 0;
	}
	if (extension)
		snprintf(ext, sizeof(ext), ".%s", extension);
	if (!*ext || !strcasecmp(ext, ".tmp"))
		strcpy(ext, ".bin");
	for (int i = 0; i < 1000; i++) {
		char suffix[8] = "", tmp[OUTPUT_MAX + 5];
		if (i)
			snprintf(suffix, sizeof(suffix), "-%d", i);
		if (snprintf(out->path, sizeof(out->path), "%s/%s%s%s", folder, base, suffix, ext) >=
		        (int)sizeof(out->path))
			return -ENAMETOOLONG;
		snprintf(tmp, sizeof(tmp), "%s.tmp", out->path);
		struct stat st;
		if (!stat(out->path, &st))
			continue;
		if (errno != ENOENT)
			return -errno;
		if (!stat(tmp, &st))
			continue;
		if (errno != ENOENT)
			return -errno;
		out->unchecked = 0;
		out->file = fw89_fs_begin(out->path);
		return out->file ? 0 : -errno;
	}
	return -EEXIST;
}
// Keep room for the phone's own files. Near the end of its flash every save takes seconds.
#define ROOM_PHONE (512u * 1024u)
#define ROOM_CARD  (64u * 1024u)
#define ROOM_STEP  (32u * 1024u)
int output_write(struct output *out, const void *data, size_t n) {
	if (!out->unchecked || out->unchecked >= ROOM_STEP) {
		bool card = !strncmp(out->path, "/card/", 6);
		uint64_t avail, total;
		if (fw89_fs_space(card ? "/card" : "/data", &avail, &total, NULL) &&
		        avail < (card ? ROOM_CARD : ROOM_PHONE) + n)
			return -ENOSPC;
		out->unchecked = 0;
	}
	out->unchecked += n;
	return fw89_fs_write(out->file, data, n);
}
int output_finish(struct output *out, int error) {
	if (!out->file)
		return error ? error : -EIO;
	if (error)
		fw89_fs_abort(out->file);
	else
		error = fw89_fs_commit(out->file);
	out->file = NULL;
	return error;
}
