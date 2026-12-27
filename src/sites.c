// SPDX-License-Identifier: MIT
// Fixed-size, origin-bound data. Only the browser worker touches this store.
#include "sites.h"
#include <fw89/fs.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
struct cookie {
	char origin[144], path[128], pair[COOKIE_MAX];
	int64_t expiry;
};
struct storage {
	char origin[144], json[STORAGE_MAX + 1];
};
struct persistent {
	unsigned version;
	struct cookie cookies[16];
	struct storage entries[4];
};
struct site_state {
	struct persistent disk;
	struct cookie session[16];
};
static struct site_state *state;
static bool dirty;
static void origin(const struct url *u, char *s) {
	snprintf(s, 144, "%s://%s:%d", u->https ? "https" : "http", u->host, url_port(u));
}
static bool valid_pair(const char *p) {
	const char *eq = strchr(p, '=');
	if (!eq || eq == p)
		return false;
	for (; *p; p++)
		if ((unsigned char)*p < 33 || (unsigned char)*p > 126 || *p == ';')
			return false;
	return true;
}
bool sites_load(void) {
	char path[128];
	if (state)
		return true;
	state = calloc(1, sizeof(*state));
	if (!state)
		return false;
	if (!fw89_fs_app_path("agave", "sites", path, sizeof(path))) {
		int fd = fw89_fs_open(path, NULL, NULL);
		if (fd >= 0) {
			if (read(fd, &state->disk, sizeof(state->disk)) != sizeof(state->disk) ||
			        state->disk.version != 1)
				memset(&state->disk, 0, sizeof(state->disk));
			close(fd);
		}
	}
	for (unsigned i = 0; i < 16; i++) {
		struct cookie *c = &state->disk.cookies[i];
		c->pair[sizeof(c->pair) - 1] = c->origin[143] = c->path[127] = 0;
		if (c->expiry <= 0 || !valid_pair(c->pair))
			c->origin[0] = 0;
	}
	for (unsigned i = 0; i < 4; i++) {
		state->disk.entries[i].origin[143] = 0;
		state->disk.entries[i].json[STORAGE_MAX] = 0;
	}
	state->disk.version = 1;
	return true;
}
void sites_save(void) {
	if (!dirty)
		return;
	char path[128];
	if (!fw89_fs_app_path("agave", "sites", path, sizeof(path)) &&
	        !fw89_fs_replace(path, &state->disk, sizeof(state->disk)))
		dirty = false;
	else
		printf("agave: site data write failed\n");
}
void sites_session_end(void) {
	sites_save();
	free(state);
	state = NULL;
	dirty = false;
}
bool sites_clear_cookies(void) {
	if (!sites_load())
		return false;
	memset(state->session, 0, sizeof(state->session));
	memset(state->disk.cookies, 0, sizeof(state->disk.cookies));
	dirty = true;
	sites_save();
	return !dirty;
}
bool sites_clear(void) {
	if (!sites_load())
		return false;
	memset(state, 0, sizeof(*state));
	state->disk.version = 1;
	dirty = true;
	sites_save();
	return !dirty;
}
static struct cookie *slot(unsigned i) {
	return i < 16 ? &state->disk.cookies[i] : &state->session[i - 16];
}
void sites_set(const struct url *u, const char *header) {
	if (strlen(header) >= COOKIE_MAX)
		return;
	char buf[COOKIE_MAX];
	strcpy(buf, header);
	char *rest = strchr(buf, ';');
	if (rest)
		*rest++ = 0;
	if (!valid_pair(buf))
		return;
	struct cookie c = {0};
	origin(u, c.origin);
	strcpy(c.pair, buf);
	const char *slash = NULL;
	for (const char *q = u->path; *q && *q != '?'; q++)
		if (*q == '/')
			slash = q;
	size_t n = slash && slash > u->path ? (size_t)(slash - u->path) : 1;
	if (n >= sizeof(c.path))
		return;
	memcpy(c.path, u->path, n);
	bool secure = false, root = false;
	while (rest) {
		while (*rest == ' ' || *rest == '\t')
			rest++;
		char *key = rest;
		rest = strchr(key, ';');
		if (rest)
			*rest++ = 0;
		if (!strcasecmp(key, "secure"))
			secure = true;
		if (!strncasecmp(key, "domain=", 7))
			return;
		if (!strncasecmp(key, "path=/", 6)) {
			if (strlen(key + 5) >= sizeof(c.path))
				return;
			strcpy(c.path, key + 5);
			root = !strcmp(c.path, "/");
		}
		if (!strncasecmp(key, "max-age=", 8)) {
			char *end;
			long age = strtol(key + 8, &end, 10);
			if (*end || end == key + 8)
				return;
			c.expiry = age <= 0 ? 1 : (int64_t)time(NULL) + (age > 34560000 ? 34560000 : age);
		}
	}
	if (secure && !u->https)
		return;
	if (!strncmp(buf, "__Secure-", 9) && !secure)
		return;
	if (!strncmp(buf, "__Host-", 7) && (!secure || !root))
		return;
	size_t name = strcspn(buf, "=") + 1;
	struct cookie *free_slot = NULL;
	for (unsigned i = 0; i < 32; i++) {
		struct cookie *old = slot(i);
		if (!strcmp(old->origin, c.origin) && !strcmp(old->path, c.path) &&
		        !strncmp(old->pair, c.pair, name)) {
			memset(old, 0, sizeof(*old));
			if (i < 16)
				dirty = true;
		}
		if ((i < 16) == (c.expiry != 0) &&
		        (!old->origin[0] || (old->expiry && old->expiry <= time(NULL))))
			free_slot = old;
	}
	if (free_slot && (!c.expiry || c.expiry > time(NULL))) {
		*free_slot = c;
		if (c.expiry)
			dirty = true;
	}
}
void sites_header(const struct url *u, char *out, size_t len) {
	char key[144];
	origin(u, key);
	out[0] = 0;
	for (unsigned i = 0; i < 32; i++) {
		struct cookie *c = slot(i);
		if (strcmp(key, c->origin) || (c->expiry && c->expiry <= time(NULL)))
			continue;
		size_t n = strlen(c->path);
		if (!n || strncmp(c->path, u->path, n) ||
		        (c->path[n - 1] != '/' && u->path[n] && u->path[n] != '/' && u->path[n] != '?'))
			continue;
		if (strlen(out) + strlen(c->pair) + 3 > len)
			continue;
		if (*out)
			strcat(out, "; ");
		strcat(out, c->pair);
	}
}
const char *sites_get(const struct url *u) {
	char key[144];
	origin(u, key);
	for (unsigned i = 0; i < 4; i++)
		if (!strcmp(key, state->disk.entries[i].origin))
			return state->disk.entries[i].json;
	return "{}";
}
int sites_put(const struct url *u, const char *value) {
	if (strlen(value) > STORAGE_MAX)
		return -1;
	char key[144];
	origin(u, key);
	struct storage *s = NULL;
	for (unsigned i = 0; i < 4; i++) {
		if (!strcmp(key, state->disk.entries[i].origin)) {
			s = &state->disk.entries[i];
			break;
		}
		if (!state->disk.entries[i].origin[0])
			s = &state->disk.entries[i];
	}
	if (!s)
		return -1;
	if (strcmp(s->json, value)) {
		strcpy(s->json, value);
		strcpy(s->origin, key);
		dirty = true;
	}
	return 0;
}
