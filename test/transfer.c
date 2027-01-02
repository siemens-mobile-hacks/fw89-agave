// SPDX-License-Identifier: MIT
// Host socket and file doubles exercise the actual HTTP receive loop.
#include "fetch.c"
#include <assert.h>
#include <sys/stat.h>

struct fw89_file_update {
	FILE *file;
	char name[128];
};
static bool fail;
static uint64_t room = 1 << 30;
bool fw89_fs_space(const char *dir, uint64_t *avail, uint64_t *total, uint64_t *unit) {
	assert(!strcmp(dir, "/data"));
	*avail = room;
	*total = 1 << 30;
	return true;
}
fw89_file_update *fw89_fs_begin(const char *path) {
	fw89_file_update *out = calloc(1, sizeof(*out));
	assert(out);
	strcpy(out->name, path);
	out->file = fopen("pending", "wb");
	assert(out->file);
	return out;
}
int fw89_fs_write(fw89_file_update *out, const void *data, size_t len) {
	if (fail)
		return -ENOSPC;
	assert(fwrite(data, 1, len, out->file) == len);
	assert(room >= len);
	room -= len;
	return 0;
}
void fw89_fs_abort(fw89_file_update *out) {
	fclose(out->file);
	assert(!remove("pending"));
	free(out);
}
int fw89_fs_commit(fw89_file_update *out) {
	assert(!fclose(out->file));
	assert(!rename("pending", out->name));
	free(out);
	return 0;
}
int fw89_fs_app_path(const char *app, const char *name, char *path, size_t cap) {
	snprintf(path, cap, "%s.%s", app, name);
	return 0;
}
int fw89_fs_open(const char *path, bool (*valid)(const char *, void *), void *ctx) {
	return open(path, O_RDONLY);
}
int fw89_fs_replace(const char *path, const void *data, size_t n) {
	if (fail)
		return -ENOSPC;
	fw89_file_update *out = fw89_fs_begin(path);
	assert(!fw89_fs_write(out, data, n));
	return fw89_fs_commit(out);
}
uint32_t fw89_tls_received(const fw89_tls *t) {
	abort();
}
int fw89_tls_read(fw89_tls *t, void *out, size_t n) {
	abort();
}
static void *send_big(void *arg) {
	int fd = *(int *)arg;
	unsigned char block[1024];
	for (unsigned i = 0; i < sizeof(block); i++)
		block[i] = i;
	for (int i = 0; i < 512; i++)
		assert(write(fd, block, sizeof(block)) == sizeof(block));
	close(fd);
	return NULL;
}
static int transfer(const char *bytes, bool chunked, bool cancel) {
	struct file_request file = {.folder = DOWNLOADS};
	struct fetch f = {
	        .file = &file, .lock = PTHREAD_MUTEX_INITIALIZER, .save = true, .cancel = cancel};
	assert(!url_parse(&f.url, "https://example.org/../test.bin?name=bad"));
	f.res.chunked = chunked;
	f.res.has_length = !chunked;
	f.res.content_length = 512 * 1024;
	int pair[2];
	assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
	pthread_t thread;
	if (!bytes)
		assert(!pthread_create(&thread, NULL, send_big, &pair[1]));
	else {
		assert(write(pair[1], bytes, strlen(bytes)) == (ssize_t)strlen(bytes));
		close(pair[1]);
	}
	char buf[19];
	uint32_t last = now_ms();
	int result = stream_file(&f, pair[0], buf, sizeof(buf), 0, &last);
	if (!result) {
		assert(f.p.total == (chunked ? 0 : 512 * 1024));
		assert(f.p.bytes == (chunked ? 5 : 512 * 1024));
		assert(!strcmp(f.p.filename, chunked ? "test-1.bin" : "test.bin"));
	}
	reset_file(&file);
	close(pair[0]);
	if (!bytes)
		pthread_join(thread, NULL);
	pthread_mutex_destroy(&f.lock);
	assert(access("pending", F_OK) < 0);
	return result;
}
// Simulate a connection loss, then supply a suffix or an ignored Range.
static void resume_test(bool restart) {
	struct file_request file = {.folder = "downloads"};
	struct fetch f = {.file = &file, .lock = PTHREAD_MUTEX_INITIALIZER, .save = true};
	assert(!url_parse(&f.url, restart ? "http://host/restart.bin" : "http://host/resume.bin"));
	char headers[] = "HTTP/1.1 200 OK\r\nContent-Length: 6\r\nETag: \"v1\"\r\n\r\n";
	parse_headers(&f.res, headers, strlen(headers));
	int pair[2];
	assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
	close(pair[1]);
	uint32_t last = now_ms();
	char buf[32] = "abc";
	assert(stream_file(&f, pair[0], buf, sizeof(buf), 3, &last) == -EIO);
	assert(file.offset == 3 && file.total == 6 && file.out.file &&
	        !strcmp(file.validator, "\"v1\""));
	struct fetch_result invalid = {
	        .status = 206, .has_length = true, .content_length = 3, .range = "bytes 2-5/6"};
	assert(!valid_suffix(&file, &invalid));
	strcpy(invalid.range, "bytes 3-6/7");
	assert(!valid_suffix(&file, &invalid));
	strcpy(invalid.range, "bytes 3-5/6");
	strcpy(invalid.validator, "\"v2\"");
	assert(!valid_suffix(&file, &invalid));
	if (!restart) {
		f.res = (struct fetch_result){0};
		char part[] = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes "
		              "3-5/6\r\nContent-Length: 3\r\nETag: \"v1\"\r\n\r\n";
		parse_headers(&f.res, part, strlen(part));
	}
	strcpy(buf, restart ? "uvwxyz" : "def");
	assert(!stream_file(&f, pair[0], buf, sizeof(buf), strlen(buf), &last));
	assert(f.res.len == 6 && f.p.bytes == 6 && f.p.total == 6);
	FILE *in = fopen(f.res.saved, "rb");
	assert(in && fread(buf, 1, sizeof(buf), in) == 6 &&
	        !memcmp(buf, restart ? "uvwxyz" : "abcdef", 6));
	fclose(in);
	close(pair[0]);
	pthread_mutex_destroy(&f.lock);
}

int main(void) {
	char dir[] = "transfer-XXXXXX";
	assert(mkdtemp(dir) && !chdir(dir));
	resume_test(false);
	resume_test(true);
	assert(!transfer(NULL, false, false));
	assert(!transfer("3;id=x\r\nabc\r\n2\r\nde\r\n0\r\nX: yes\r\n\r\n", true, false));
	FILE *in = fopen("downloads/test.bin", "rb");
	assert(in);
	for (int i = 0; i < 512 * 1024; i++)
		assert(fgetc(in) == (i & 255));
	assert(fgetc(in) == EOF);
	fclose(in);
	in = fopen("downloads/test-1.bin", "rb");
	char buf[6] = {0};
	assert(in && fread(buf, 1, 6, in) == 5 && !strcmp(buf, "abcde"));
	fclose(in);
	assert(transfer("short", false, false) < 0);
	assert(transfer("1\r\nx\r\n0\r\n", true, false) < 0);
	assert(transfer("2\r\nx", true, false) < 0);
	assert(transfer("abc", false, true) == -ECANCELED);
	fail = true;
	assert(transfer("abc", false, false) == -ENOSPC);
	fail = false;
	// The phone keeps some room for itself.
	static char much[80 * 1024 + 1];
	memset(much, 'x', sizeof(much) - 1);
	room = 512 * 1024 - 1;
	assert(transfer("abc", false, false) == -ENOSPC && room == 512 * 1024 - 1);
	room = 544 * 1024;
	assert(transfer(much, false, false) == -ENOSPC && room >= 480 * 1024 - 19);
	room = 1 << 30;
	assert(access("downloads/test-2.bin", F_OK) < 0);
	struct library lib = {0}, reopened = {0};
	library_load(&lib);
	for (int i = 0; i < 30; i++) {
		char url[100];
		snprintf(url, sizeof(url), "https://example.org/%d", i);
		assert(!remember(&lib, url));
	}
	assert(lib.recent.count == 24 && !strcmp(lib.recent.urls[23], "https://example.org/6"));
	assert(!toggle_mark(&lib, "https://example.org/"));
	library_load(&reopened);
	assert(!memcmp(&lib, &reopened, sizeof(lib)));
	fail = true;
	assert(clear_recent(&lib) < 0 && lib.recent.count == 24);
	fail = false;
	assert(!clear_recent(&lib) && !lib.recent.count);
	assert(!toggle_mark(&lib, "https://example.org/") && !lib.marks.count);
	remove("agave.history");
	remove("agave.bookmarks");
	remove("downloads/restart.bin");
	remove("downloads/resume.bin");
	remove("downloads/test.bin");
	remove("downloads/test-1.bin");
	assert(!rmdir("downloads") && !chdir("..") && !rmdir(dir));
}
