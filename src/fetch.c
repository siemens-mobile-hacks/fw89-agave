/* SPDX-License-Identifier: MIT */
/* One HTTP/1.1 GET on a thread (fetch.h), over TCP or over the SDK's TLS client. */
#include <arpa/inet.h>
#include <errno.h>
#include <ctype.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "fetch.h"
#include "chunks.h"

#define BUFFER_INITIAL FETCH_HEADERS_MAX
#define RETRY_MS       250 /* one recv wait: cancel and the timeout are checked between them */

struct fetch {
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t done;
	bool cancel, save, page;
	struct file_request *file;
	struct fetch_progress p;
	struct fetch_result res;
	char request[URL_MAX + 512 + FORM_MAX + 1024];
	struct url url;
	fw89_tls *tls;     /* from the handshake to the end of the fetch */
	uint32_t received; /* fw89_tls_received() when last looked at */
#ifdef FW89_DEBUG
	uint32_t t0, t_dns, t_connect, t_tls, t_request, t_answer; /* the timeline's milestones */
#endif
};

#ifdef FW89_DEBUG
#define MILESTONE(f, m) ((f)->m = now_ms())
#else
#define MILESTONE(f, m) ((void)0)
#endif

static uint32_t now_ms(void) {
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void set_state(struct fetch *f, uint8_t state) {
	pthread_mutex_lock(&f->lock);
	f->p.state = state;
	pthread_mutex_unlock(&f->lock);
}

static bool cancelled(struct fetch *f) {
	bool c;

	pthread_mutex_lock(&f->lock);
	c = f->cancel;
	pthread_mutex_unlock(&f->lock);
	return c;
}

static void set_bytes(struct fetch *f, size_t body) {
	pthread_mutex_lock(&f->lock);
	f->p.bytes = !f->save && body > FETCH_MAX ? FETCH_MAX : (uint32_t)body;
	pthread_mutex_unlock(&f->lock);
}

static void set_nonblock(int fd, bool on) {
	int flags = fcntl(fd, F_GETFL);

	fcntl(fd, F_SETFL, on ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}

static void set_timeout(int fd, int name, unsigned ms) {
	struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000};

	setsockopt(fd, SOL_SOCKET, name, &tv, sizeof(tv));
}

/* A blocking connect waits for the stack's own timeout; this one gives up after ms, or when
   cancelled. */
static int connect_within(
        struct fetch *f, int fd, const struct sockaddr *sa, socklen_t len, unsigned ms) {
	int err = 0;
	socklen_t n = sizeof(err);
	struct pollfd pfd = {.fd = fd, .events = POLLOUT};
	uint32_t start = now_ms();

	set_nonblock(fd, true);
	if (connect(fd, sa, len) != 0) {
		if (errno != EINPROGRESS) {
			err = -errno;
			goto done;
		}
		for (;;) {
			if (cancelled(f)) {
				err = -ECANCELED;
				goto done;
			}
			if (now_ms() - start >= ms) {
				err = -ETIMEDOUT;
				goto done;
			}
			int r = poll(&pfd, 1, RETRY_MS);
			if (r > 0)
				break;
			if (r < 0 && errno != EINTR) {
				err = -errno;
				goto done;
			}
		}
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n) < 0)
			err = -errno;
		else
			err = err ? -err : 0;
	}
done:
	set_nonblock(fd, false);
	return err;
}

/* The address: a number, or a name for the resolver (-ENOENT when it has none). */
static int resolve(const struct url *u, struct sockaddr_in *sa) {
	struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *ai;
	int r;

	memset(sa, 0, sizeof(*sa));
	sa->sin_family = AF_INET;
	sa->sin_port = htons((uint16_t)url_port(u));
	if (inet_pton(AF_INET, u->host, &sa->sin_addr) == 1)
		return 0;
	r = getaddrinfo(u->host, NULL, &hints, &ai);
	if (r)
		return -ENOENT;
	*sa = *(struct sockaddr_in *)ai->ai_addr;
	sa->sin_port = htons((uint16_t)url_port(u));
	freeaddrinfo(ai);
	return 0;
}

/* Writes all of it. Through TLS the socket may take a rest between records: -EAGAIN from the
   client is a wait of up to the socket's timeout, not the end of the time (FETCH_TIMEOUT_MS
   without progress, from the start). */
static int send_all(struct fetch *f, int fd, const char *p, size_t len) {
	uint32_t start = now_ms();

	while (len) {
		ssize_t n;

		if (cancelled(f))
			return -ECANCELED;
		if (f->tls) {
			n = fw89_tls_write(f->tls, p, len);
			if (n == -EAGAIN) {
				if (now_ms() - start >= FETCH_TIMEOUT_MS)
					return -ETIMEDOUT;
				continue;
			}
			if (n < 0)
				return (int)n;
		} else {
			n = send(fd, p, len, 0);
			if (n < 0) {
				if (errno == EINTR)
					continue;
				return errno == EAGAIN || errno == EWOULDBLOCK ? -ETIMEDOUT : -errno;
			}
		}
		p += n;
		len -= (size_t)n;
	}
	return 0;
}

/* Over TLS, bytes from the server are an answer before they make a whole record: a record of
   16 KiB takes GPRS most of a minute. */
static void heard(struct fetch *f, uint32_t *last) {
	uint32_t n = fw89_tls_received(f->tls);

	if (n != f->received) {
		f->received = n;
		*last = now_ms();
	}
}

static unsigned read_deadline(const struct fetch *f) {
	// A lower idle limit only after the page is underway. The TLS byte
	// counter includes incomplete records, so a slow transfer can continue.
	if (f->page && f->res.status == 200 && f->res.len && FETCH_TIMEOUT_MS > 20000)
		return 20000;
	return FETCH_TIMEOUT_MS;
}

/* Reads once: 0 with data, 1 at the end of the stream, a negative errno otherwise. *last is
   the time of the last data, for the timeout. Over TLS the client's own -EAGAIN (its socket
   wait ended without a record) counts like a timed-out recv, unless bytes of one came. */
static int recv_some(struct fetch *f, int fd, char *buf, size_t cap, size_t *len, uint32_t *last) {
	for (;;) {
		ssize_t n;

		if (cancelled(f))
			return -ECANCELED;
		if (f->tls) {
			n = fw89_tls_read(f->tls, buf + *len, cap - *len);
			if (n == -EAGAIN) {
				heard(f, last);
				if (now_ms() - *last >= read_deadline(f))
					return -ETIMEDOUT;
				continue;
			}
			if (n < 0)
				return (int)n;
		} else {
			n = recv(fd, buf + *len, cap - *len, 0);
			if (n < 0) {
				if (errno == EINTR)
					continue;
				if (errno == EAGAIN || errno == EWOULDBLOCK) {
					if (now_ms() - *last >= read_deadline(f))
						return -ETIMEDOUT;
					continue;
				}
				return -errno;
			}
		}
		if (n > 0) {
			*len += (size_t)n;
			*last = now_ms();
			return 0;
		}
		return 1;
	}
}

/* The TLS handshake, a step at a time: the socket's own timeouts pace it, and Cancel and the
   limit (FETCH_TIMEOUT_MS without a byte from the server) are heard between the steps. The
   session (f->tls) is made before the connect: the first one parses the root certificates, and
   a server counts the handshake's time from the connect (example.com's: 15.2 s). */
static int secure(struct fetch *f, int fd) {
	uint32_t last = now_ms();
	int ret;

	f->received = 0;
	for (;;) {
		ret = fw89_tls_open(f->tls, fd);
		if (ret != -EAGAIN)
			return ret;
		if (cancelled(f))
			return -ECANCELED;
		heard(f, &last);
		if (now_ms() - last >= FETCH_TIMEOUT_MS)
			return -ETIMEDOUT;
	}
}

/* Keeps why TLS failed with the result, for the app and the log: the TLS client's reason, when
   it has one that isn't the socket's own (a page cut by a reset stays a socket error). */
static void tls_failure(const struct fetch *f, struct fetch_result *res, int err) {
	enum fw89_tls_error error = f->tls ? fw89_tls_error(f->tls) : FW89_TLS_OK;

	(void)err;
	if (error != FW89_TLS_OK && error != FW89_TLS_ERR_IO) {
		res->tls_error = (uint8_t)fw89_tls_error(f->tls);
		fw89_tls_error_text(f->tls, res->tls_text, sizeof(res->tls_text));
	}
}

/* Grows the buffer to hold at least need bytes; 0, or -ENOMEM. */
static int grow(char **buf, size_t *cap, size_t need, size_t limit) {
	size_t ncap = *cap;

	if (*cap >= need)
		return 0;
	while (ncap < need && ncap < limit)
		ncap *= 2;
	if (ncap > limit)
		ncap = limit;
	if (ncap < need)
		return -ENOMEM;
	char *n = realloc(*buf, ncap);

	if (!n)
		return -ENOMEM;
	*buf = n;
	*cap = ncap;
	return 0;
}

static const char *find(const char *hay, size_t n, const char *needle) {
	size_t m = strlen(needle);

	if (m > n)
		return NULL;
	for (size_t i = 0; i + m <= n; i++)
		if (!memcmp(hay + i, needle, m))
			return hay + i;
	return NULL;
}

static bool ifind(const char *hay, const char *needle) {
	size_t n = strlen(needle);

	for (; *hay; hay++)
		if (!strncasecmp(hay, needle, n))
			return true;
	return false;
}

static bool iequals(const char *a, size_t n, const char *b) {
	return strlen(b) == n && !strncasecmp(a, b, n);
}

static char *trim(char *s) {
	size_t n;

	while (*s == ' ' || *s == '\t')
		s++;
	n = strlen(s);
	while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
		s[--n] = '\0';
	return s;
}

static void copy(char *dst, size_t cap, const char *src) {
	snprintf(dst, cap, "%s", src);
}

/* The status line and the headers in buf[0, header_len); the body follows them. */
static void parse_headers(struct fetch_result *res, char *buf, size_t header_len) {
	char *line = buf, *end = buf + header_len;
	bool first = true;

	while (line < end) {
		char *eol = memchr(line, '\n', (size_t)(end - line));
		char *next = eol ? eol + 1 : end;
		size_t n = eol && eol > line && eol[-1] == '\r' ? (size_t)(eol - line - 1)
		                                                : (size_t)((eol ? eol : end) - line);

		line[n] = '\0';
		if (first) {
			first = false;
			if (!strncmp(line, "HTTP/", 5)) {
				char *sp = strchr(line + 5, ' ');

				if (sp && sp[1] >= '0' && sp[1] <= '9' && sp[2] >= '0' && sp[2] <= '9' &&
				        sp[3] >= '0' && sp[3] <= '9') {
					res->status = (sp[1] - '0') * 100 + (sp[2] - '0') * 10 + (sp[3] - '0');
					copy(res->reason, sizeof(res->reason), sp[4] == ' ' ? sp + 5 : sp + 4);
				}
				if (res->status < 200 || res->status == 204 || res->status == 304)
					res->no_body = true;
			}
		} else if (n) {
			char *colon = strchr(line, ':');

			if (colon) {
				*colon = '\0';
				char *value = trim(colon + 1);
				size_t name_n = (size_t)(colon - line);

				if (iequals(line, name_n, "set-cookie") && res->cookie_count < 4 &&
				        strlen(value) < COOKIE_MAX) {
					strcpy(res->cookies[res->cookie_count++], value);
				} else if (iequals(line, name_n, "cache-control")) {
					res->no_store |= ifind(value, "no-store") || ifind(value, "no-cache");
				} else if (iequals(line, name_n, "content-range")) {
					if (*res->range || strlen(value) >= sizeof(res->range))
						res->bad_length = true;
					else
						strcpy(res->range, value);
				} else if (iequals(line, name_n, "etag") ||
				           iequals(line, name_n, "last-modified")) {
					bool tag = iequals(line, name_n, "etag");
					if (*value && strlen(value) < sizeof(res->validator) &&
					        !strpbrk(value, "\r\n") && (tag ? *value == '"' : !*res->validator))
						strcpy(res->validator, value);
				} else if (iequals(line, name_n, "content-length")) {
					char *end;
					errno = 0;
					unsigned long amount = strtoul(value, &end, 10);
					if (errno || !*value || *end || *value == '-' || amount >= UINT32_MAX ||
					        (res->has_length && res->content_length != amount))
						res->bad_length = true;
					res->has_length = true;
					res->content_length = amount;
				} else if (iequals(line, name_n, "content-encoding")) {
					res->gzip = !strcasecmp(value, "gzip");
					res->unsupported = !res->gzip && strcasecmp(value, "identity");
				} else if (iequals(line, name_n, "transfer-encoding")) {
					if (ifind(value, "chunked"))
						res->chunked = true;
				} else if (iequals(line, name_n, "location")) {
					value[strcspn(value, "#")] = '\0';
					res->location_long = strlen(value) > URL_MAX;
					copy(res->location, sizeof(res->location), res->location_long ? "" : value);
				} else if (iequals(line, name_n, "content-disposition")) {
					res->attachment = !strncasecmp(value, "attachment", 10);
				} else if (iequals(line, name_n, "content-type")) {
					copy(res->content_type, sizeof(res->content_type), value);
				}
			}
		}
		if (!eol || !n)
			break; /* the end of the input, or the empty line that ends the headers */
		line = next;
	}
}

// Keep the wire bytes intact until the decoder can produce a complete page
// or the full bounded prefix. Retry at doubling intervals to bound the work.
static bool gzip_ready(struct fetch_result *res, const char *wire) {
	struct fetch_result probe = {.gzip = true, .len = res->len};
	memcpy(probe.content_type, res->content_type, sizeof(probe.content_type));
	probe.body = malloc(probe.len);
	if (!probe.body)
		return false;
	memcpy(probe.body, wire, probe.len);
	if (res->chunked)
		probe.len = dechunk(probe.body, probe.len, NULL);
	if (fetch_unpack(&probe)) {
		free(probe.body);
		return false;
	}
	res->body = probe.body;
	res->len = probe.len;
	res->truncated = probe.truncated;
	res->shortened = probe.shortened;
	res->gzip = false;
	res->chunked = false;
	return true;
}

// Only append the exact requested suffix of the same representation.
static bool range_number(const char **src, char delimiter, uint32_t *out) {
	char *end;
	if (!isdigit((unsigned char)**src))
		return false;
	errno = 0;
	unsigned long value = strtoul(*src, &end, 10);
	if (errno || value >= UINT32_MAX || *end != delimiter)
		return false;
	*src = end + 1;
	*out = value;
	return true;
}
static bool valid_suffix(struct file_request *file, struct fetch_result *r) {
	const char *p = r->range;
	uint32_t first, last, total;
	if (!file->out.file || !file->offset || strncasecmp(p, "bytes ", 6))
		return false;
	p += 6;
	if (!range_number(&p, '-', &first) || !range_number(&p, '/', &last) ||
	        !range_number(&p, 0, &total) || first != file->offset || first > last ||
	        last + 1 != total || (file->total && file->total != total) ||
	        (r->has_length && r->content_length != total - first) ||
	        (*file->validator && *r->validator && strcmp(file->validator, r->validator)))
		return false;
	file->total = total;
	return true;
}
static void reset_file(struct file_request *file) {
	output_finish(&file->out, -ECANCELED);
	file->offset = file->total = 0;
	file->validator[0] = 0;
}

// Stream to a pending update. Pause keeps its handle open, even on phone flash.
static int stream_file(struct fetch *f, int fd, char *buf, size_t cap, size_t len, uint32_t *last) {
	struct fetch_result *r = &f->res;
	struct file_request *file = f->file;
	int err = 0;
	if (r->unsupported || r->bad_length)
		return -EINVAL;
	if (r->status == 206) {
		if (!valid_suffix(file, r))
			return -EINVAL;
		printf("agave: resumed at %u of %u\n", (unsigned)file->offset, (unsigned)file->total);
	} else {
		// Range ignored or If-Range failed. Never append a full response.
		if (file->offset)
			printf("agave: download restarting\n");
		reset_file(file);
		err = output_begin_at(&file->out, &f->url, NULL, file->folder);
		if (err)
			return err;
		file->total = r->has_length && !r->chunked ? r->content_length : 0;
		strcpy(file->validator, r->validator);
	}
	r->len = file->offset;
	pthread_mutex_lock(&f->lock);
	strcpy(f->p.filename, strrchr(file->out.path, '/') + 1);
	f->p.total = file->total;
	f->p.bytes = file->offset;
	pthread_mutex_unlock(&f->lock);
	uint32_t left = r->content_length;
	enum {
		SIZE,
		DATA,
		CRLF,
		TRAILER
	} phase = r->chunked ? SIZE : DATA;
	size_t pos = 0;
	for (;;) {
		if (cancelled(f)) {
			err = -ECANCELED;
			break;
		}
		size_t avail = len - pos;
		if (phase == DATA) {
			bool framed = r->has_length || r->chunked;
			if (framed && !left) {
				if (!r->chunked)
					break;
				phase = CRLF;
				continue;
			}
			if (avail) {
				size_t n = framed && left < avail ? left : avail;
				if (n > UINT32_MAX - r->len) {
					err = -EFBIG;
					break;
				}
				err = fw89_fs_write(file->out.file, buf + pos, n);
				if (err)
					break;
				pos += n;
				r->len += n;
				file->offset = r->len;
				if (framed)
					left -= n;
				set_bytes(f, r->len);
				continue;
			}
		} else {
			char *eol = memchr(buf + pos, '\n', avail);
			if (eol) {
				char *line = buf + pos;
				pos = (size_t)(eol - buf) + 1;
				if (eol == line || eol[-1] != '\r') {
					err = -EIO;
					break;
				}
				eol[-1] = 0;
				if (phase == SIZE) {
					char *end;
					if (!isxdigit((unsigned char)*line)) {
						err = -EIO;
						break;
					}
					errno = 0;
					unsigned long n = strtoul(line, &end, 16);
					if (errno || n >= UINT32_MAX || (*end && *end != ';')) {
						err = -EIO;
						break;
					}
					left = n;
					phase = left ? DATA : TRAILER;
				} else if (phase == CRLF) {
					if (*line) {
						err = -EIO;
						break;
					}
					phase = SIZE;
				} else if (!*line)
					break;
				continue;
			}
		}
		memmove(buf, buf + pos, avail);
		pos = 0;
		len = avail;
		if (len == cap) {
			err = -E2BIG;
			break;
		}
		int got = recv_some(f, fd, buf, cap, &len, last);
		if (got) {
			if (got < 0)
				err = got;
			else if (r->chunked || r->has_length)
				err = -EIO;
			break;
		}
	}
	if (!err && cancelled(f))
		err = -ECANCELED;
	if (!err && file->total && file->offset != file->total)
		err = -EIO;
	if (err && file->offset && (!file->total || file->offset < file->total) &&
	        (err == -ECANCELED || err == -ETIMEDOUT || err == -ECONNRESET || err == -EIO ||
	                err == -EPIPE))
		return err;
	err = output_finish(&file->out, err);
	if (!err)
		strcpy(r->saved, file->out.path);
	else
		reset_file(file);
	return err;
}

static void *run(void *arg) {
	struct fetch *f = arg;
	struct fetch_result *res = &f->res;
	struct sockaddr_in sa;
	char *buf = NULL;
	size_t cap = BUFFER_INITIAL, len = 0, header_len = 0, limit;
	int fd = -1, err = 0;
	uint32_t last;

	res->err = -EIO;
	MILESTONE(f, t0);
	set_state(f, FETCH_RESOLVING);
	err = resolve(&f->url, &sa);
	if (err)
		goto out;
	MILESTONE(f, t_dns);
	if (f->url.https) {
		f->tls = fw89_tls_new(f->url.host);
		if (!f->tls) {
			err = -errno;
			goto out;
		}
	}
	set_state(f, FETCH_CONNECTING);
	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		err = -errno;
		goto out;
	}
	set_timeout(fd, SO_SNDTIMEO, FETCH_TIMEOUT_MS);
	set_timeout(fd, SO_RCVTIMEO, RETRY_MS);
	err = connect_within(f, fd, (struct sockaddr *)&sa, sizeof(sa), FETCH_TIMEOUT_MS);
	if (err)
		goto out;
	MILESTONE(f, t_connect);
	if (f->url.https) {
		set_state(f, FETCH_SECURING);
		err = secure(f, fd);
		if (err)
			goto out;
		MILESTONE(f, t_tls);
	}
	set_state(f, FETCH_SENDING);
	err = send_all(f, fd, f->request, strlen(f->request));
	if (err)
		goto out;
	MILESTONE(f, t_request);
	set_state(f, FETCH_RECEIVING);
	last = now_ms(); /* the answer's time starts with the request sent, not with the fetch */
	buf = malloc(cap);
	if (!buf) {
		err = -ENOMEM;
		goto out;
	}
	/* An interim response and the final one can share a single read. */
	for (unsigned interim = 0;; interim++) {
		size_t scan = 0;
		for (;;) {
			const char *sep = find(buf + scan, len - scan, "\r\n\r\n");
			header_len = sep ? (size_t)(sep - buf) + 4 : 0;
			if (!sep && (sep = find(buf + scan, len - scan, "\n\n")))
				header_len = (size_t)(sep - buf) + 2;
			if (header_len || len >= FETCH_HEADERS_MAX || len >= cap)
				break;
			scan = len > 3 ? len - 3 : 0; // Keep delimiters split across reads.
			err = recv_some(f, fd, buf, cap, &len, &last);
			if (err < 0)
				goto out;
			if (err == 1) {
				err = 0;
				break;
			}
#ifdef FW89_DEBUG
			if (!f->t_answer)
				MILESTONE(f, t_answer);
#endif
		}
		if (len < 5 || memcmp(buf, "HTTP/", 5)) {
			if (interim) {
				err = -EIO;
				goto out;
			}
			header_len = 0;
			break;
		}
		if (!header_len || header_len > FETCH_HEADERS_MAX) {
			err = len >= FETCH_HEADERS_MAX ? -E2BIG : -EIO;
			goto out;
		}
		parse_headers(res, buf, header_len);
		if (res->status >= 200)
			break;
		if (res->status < 100 || res->status == 101 || interim >= 8) {
			err = -EIO;
			goto out;
		}
		len -= header_len;
		memmove(buf, buf + header_len, len);
		memset(res, 0, sizeof(*res));
	}
	pthread_mutex_lock(&f->lock);
	if (!f->save)
		f->p.total = res->chunked || res->content_length > FETCH_MAX ? 0 : res->content_length;
	pthread_mutex_unlock(&f->lock);
	res->len = res->no_body ? 0 : len - header_len;
	// A normal link to a file needs an explicit Save before we fetch its body.
	if (f->page && res->status == 200 &&
	        (res->attachment ||
	                (*res->content_type && strncasecmp(res->content_type, "text/", 5) &&
	                        strncasecmp(res->content_type, "image/", 6) &&
	                        strncasecmp(res->content_type, "application/xhtml+xml", 21)))) {
		res->offer = true;
		res->len = 0;
		goto out;
	}
	if (f->save && res->status != 200 && res->status != 206)
		goto out;
	if (f->save && res->gzip) {
		if (res->status != 200 || res->bad_length) {
			err = -EINVAL;
			goto out;
		}
		reset_file(f->file);
	}
	if (f->save && !res->gzip) {
		memmove(buf, buf + header_len, res->len);
		size_t initial = res->len;
		res->len = 0;
		err = stream_file(f, fd, buf, cap, initial, &last);
		goto out;
	}
	limit = FETCH_MAX + header_len + 1;
	if (res->chunked)
		limit = 2 * FETCH_MAX + header_len + 1;
	bool html = f->page && res->status == 200 && !res->unsupported && !res->bad_length &&
	        (!strncasecmp(res->content_type, "text/html", 9) ||
	                !strncasecmp(res->content_type, "application/xhtml+xml", 21));
	size_t probe_at = 64 * 1024, chunk_offset = 0;
	while (!res->no_body) {
		set_bytes(f, res->len);
		if (cancelled(f)) {
			err = -ECANCELED;
			break;
		}
		if (res->chunked) {
			// A keep-alive server need not close after the terminal chunk.
			if (res->len && buf[len - 1] == '\n') {
				bool complete;
				probe_chunks(buf + header_len, res->len, &complete, &chunk_offset);
				if (complete)
					break;
			}
		} else if (res->has_length && !res->bad_length && res->len >= res->content_length) {
			res->len = res->content_length;
			break;
		}
		if (!f->save && res->gzip && !res->unsupported && res->status == 200 &&
		        res->len >= probe_at && res->len < FETCH_MAX) {
			if (gzip_ready(res, buf + header_len))
				goto out;
			probe_at *= 2;
		}
		if (len >= cap) {
			/* The buffer is as large as it gets: the rest of the page is dropped. */
			if (grow(&buf, &cap, cap + 1, limit) < 0) {
				res->truncated = true;
				break;
			}
		}
		int r = recv_some(f, fd, buf, cap, &len, &last);

		if (r == 1) {
			if (html && res->len && (res->chunked ||
			        (res->has_length && res->len < res->content_length)))
				res->interrupted = true;
			break;
		}
		if (r < 0) {
			if (html && res->len && (r == -ETIMEDOUT || r == -ECONNRESET ||
			        r == -ENOTCONN || r == -EPIPE)) {
				printf("agave: interrupted err=%d body=%u tls_rx=%u\n", r, (unsigned)res->len,
				        f->tls ? (unsigned)fw89_tls_received(f->tls) : 0);
				res->interrupted = true;
			} else
				err = r;
			break;
		}
		res->len = len - header_len;
	}
	if (err)
		goto out;
	if (res->chunked) {
		bool complete = false;
		probe_chunks(buf + header_len, res->len, &complete, &chunk_offset);
		if (!complete)
			res->truncated = true;
		res->len = dechunk(buf + header_len, res->len, NULL);
	} else if (res->has_length && res->len < res->content_length)
		res->truncated = true;
	if (res->interrupted)
		res->truncated = true;
	if (res->len >= FETCH_MAX) {
		res->len = FETCH_MAX;
		res->truncated = true;
	}
	if (res->len >= cap && grow(&buf, &cap, res->len + 1, limit + 1) < 0) {
		err = -ENOMEM;
		goto out;
	}
	memmove(buf, buf + header_len, res->len);
	buf[res->len] = '\0';
	res->body = buf;
	buf = NULL;
	if (f->save) {
		struct file_request *file = f->file;
		err = fetch_unpack(res);
		if (!err && (res->shortened || res->truncated))
			err = -EIO;
		if (!err)
			err = output_begin_at(&file->out, &f->url, NULL, file->folder);
		for (size_t off = 0; !err && off < res->len; off += 4096)
			err = cancelled(f) ? -ECANCELED
			                   : fw89_fs_write(file->out.file, res->body + off,
			                             res->len - off < 4096 ? res->len - off : 4096);
		err = output_finish(&file->out, err);
		if (!err)
			strcpy(res->saved, file->out.path);
	}
out:
	free(buf);
	if (f->tls) {
		tls_failure(f, res, err);
		if (err || res->interrupted) /* the close_notify is a courtesy: no waiting for a peer that isn't answering */
			set_timeout(fd, SO_SNDTIMEO, RETRY_MS);
		fw89_tls_close(f->tls);
		f->tls = NULL;
	}
	if (fd >= 0)
		close(fd);
#ifdef FW89_DEBUG
	{
		uint32_t end = now_ms();
#define SINCE(m) (f->m ? (int)(f->m - f->t0) : -1)
		printf("browser: timeline dns %d connect %d tls %d request %d answer %d end %d ms (err "
		       "%d)\n",
		        SINCE(t_dns), SINCE(t_connect), SINCE(t_tls), SINCE(t_request), SINCE(t_answer),
		        (int)(end - f->t0), err);
#undef SINCE
	}
#endif
	if (f->save && !err && *res->saved) {
		extern void verify_file(const char *);
		verify_file(res->saved);
		printf("agave: saved %s bytes=%u\n", res->saved, (unsigned)res->len);
	}
	res->err = err;
	if (err)
		res->len = 0;
	set_bytes(f, res->len);
	pthread_mutex_lock(&f->lock);
	f->p.finished = true;
	pthread_cond_signal(&f->done);
	pthread_mutex_unlock(&f->lock);
	return NULL;
}

fetch *fetch_start(const struct url *u, const char *post, const char *cookies, enum fetch_mode mode,
        struct file_request *file, int prio, int *err) {
	struct fetch *f = calloc(1, sizeof(*f));
	pthread_attr_t attr;
	int r;

	*err = -ENOMEM;
	if (!f)
		return NULL;
	f->url = *u;
	bool save = mode == FILE_REQUEST;
	f->save = save;
	f->page = mode == PAGE_REQUEST;
	f->file = file;
	char headers[256] = "";
	if (file && file->offset) {
		f->p.bytes = file->offset;
		f->p.total = file->total;
		snprintf(headers, sizeof(headers), "Range: bytes=%u-\r\n%s%s%s", (unsigned)file->offset,
		        *file->validator ? "If-Range: " : "", file->validator,
		        *file->validator ? "\r\n" : "");
	}
	if (post)
		snprintf(headers, sizeof(headers),
		        "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\n",
		        (unsigned)strlen(post));
	// Let the HTTPS reader finish the final TLS record before closing
	// the socket. Content-Length or the final chunk ends a framed reply.
	int bytes = snprintf(f->request, sizeof(f->request),
	        "%s %s HTTP/1.1\r\n"
	        "Host: %s%s%s\r\n"
	        "User-Agent: FW89-Agave/1.13\r\n"
	        "Accept: text/html, text/plain;q=0.9, */*;q=0.5\r\n"
	        "Accept-Encoding: %s\r\n"
	        "%s%s%s%sConnection: %s\r\n\r\n%s",
	        post ? "POST" : "GET", u->path, u->host, u->port[0] ? ":" : "", u->port,
	        save ? "identity" : "gzip", headers, *cookies ? "Cookie: " : "", cookies,
	        *cookies ? "\r\n" : "", !save && !post && u->https ? "keep-alive" : "close", post ? post : "");
	if (bytes < 0 || (size_t)bytes >= sizeof(f->request)) {
		free(f);
		*err = -E2BIG;
		return NULL;
	}
	pthread_mutex_init(&f->lock, NULL);
	pthread_cond_init(&f->done, NULL);
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, FETCH_STACK_SIZE);
	if (prio > 0) {
		struct sched_param sp = {.sched_priority = prio};

		pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
		pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
		pthread_attr_setschedparam(&attr, &sp);
	}
	r = pthread_create(&f->thread, &attr, run, f);
	if (r != 0 && prio > 0) {
		pthread_attr_setinheritsched(&attr, PTHREAD_INHERIT_SCHED);
		r = pthread_create(&f->thread, &attr, run, f);
	}
	pthread_attr_destroy(&attr);
	if (r != 0) {
		pthread_cond_destroy(&f->done);
		pthread_mutex_destroy(&f->lock);
		free(f);
		*err = -r;
		return NULL;
	}
	return f;
}

void fetch_get(fetch *f, struct fetch_progress *out) {
	pthread_mutex_lock(&f->lock);
	*out = f->p;
	pthread_mutex_unlock(&f->lock);
}

// The foreground page worker needs both a prompt completion wakeup and
// periodic opportunities to check Stop and the subresource deadline.
void fetch_wait(fetch *f, struct fetch_progress *out) {
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_nsec += 100000000;
	if (ts.tv_nsec >= 1000000000) {
		ts.tv_nsec -= 1000000000;
		ts.tv_sec++;
	}
	pthread_mutex_lock(&f->lock);
	if (!f->p.finished)
		pthread_cond_timedwait(&f->done, &f->lock, &ts);
	*out = f->p;
	pthread_mutex_unlock(&f->lock);
}

void fetch_cancel(fetch *f) {
	pthread_mutex_lock(&f->lock);
	f->cancel = true;
	pthread_mutex_unlock(&f->lock);
}

int fetch_finish(fetch *f, struct fetch_result *res) {
	pthread_join(f->thread, NULL);
	*res = f->res;
	pthread_cond_destroy(&f->done);
	pthread_mutex_destroy(&f->lock);
	free(f);
	return res->err;
}
