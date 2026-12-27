// SPDX-License-Identifier: MIT
// Use a temporary host file in place of the SDK's atomic file store.
#include "sites.h"
#include <fw89/fs.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
static FILE *data;
int fw89_fs_app_path(const char *id, const char *name, char *buf, size_t n) {
	assert(!strcmp(id, "agave") && !strcmp(name, "sites") && n > 5);
	strcpy(buf, "test");
	return 0;
}
int fw89_fs_open(const char *path, bool (*valid)(const char *, void *), void *ctx) {
	if (!data)
		return -1;
	rewind(data);
	return dup(fileno(data));
}
int fw89_fs_replace(const char *path, const void *bytes, size_t n) {
	if (data)
		fclose(data);
	data = tmpfile();
	assert(data);
	return fwrite(bytes, 1, n, data) == n && !fflush(data) ? 0 : -1;
}
int main(void) {
	struct url a, b;
	char line[1024];
	assert(!url_parse(&a, "https://example.test/path/doc"));
	assert(sites_load());
	sites_set(&a, "session=1");
	sites_set(&a, "token=2; Path=/path; Secure; Max-Age=3600");
	sites_set(&a, "skip=1; Domain=example.test");
	sites_set(&a, "invalid=2\r\nfoo");
	sites_header(&a, line, sizeof(line));
	assert(!strcmp(line, "token=2; session=1"));
	assert(!sites_put(&a, "{\"test\":1}"));
	const char *other[] = {
	        "http://example.test/path", "https://example.test:444/path", "https://other.test/path"};
	for (int i = 0; i < 3; i++) {
		assert(!url_parse(&b, other[i]));
		sites_header(&b, line, sizeof(line));
		assert(!*line);
		assert(!strcmp(sites_get(&b), "{}"));
	}
	assert(!url_parse(&b, "https://example.test/pathology"));
	sites_header(&b, line, sizeof(line));
	assert(!*line);
	sites_session_end();
	assert(sites_load());
	sites_header(&a, line, sizeof(line));
	assert(!strcmp(line, "token=2"));
	assert(!strcmp(sites_get(&a), "{\"test\":1}"));
	sites_set(&a, "token=gone; Max-Age=0; Path=/path");
	sites_header(&a, line, sizeof(line));
	assert(!*line);
	assert(!url_parse(&b, "https://other.test/"));
	sites_set(&a, "id=one; Max-Age=3600");
	sites_set(&a, "session=one");
	sites_set(&b, "id=two; Max-Age=3600");
	sites_set(&b, "session=two");
	sites_save();
	assert(sites_clear_cookies());
	sites_header(&a, line, sizeof(line));
	assert(!*line);
	sites_header(&b, line, sizeof(line));
	assert(!*line);
	sites_session_end();
	assert(sites_load());
	sites_header(&a, line, sizeof(line));
	assert(!*line);
	sites_header(&b, line, sizeof(line));
	assert(!*line);
	assert(!strcmp(sites_get(&a), "{\"test\":1}"));
	// Clearing also works before site data is enabled in a new session.
	sites_set(&b, "id=two; Max-Age=3600");
	sites_session_end();
	assert(sites_clear_cookies());
	sites_header(&b, line, sizeof(line));
	assert(!*line);
	assert(!strcmp(sites_get(&a), "{\"test\":1}"));
	assert(sites_clear());
	sites_session_end();
	assert(sites_load());
	assert(!strcmp(sites_get(&a), "{}"));
	sites_session_end();
	fclose(data);
}
