// SPDX-License-Identifier: MIT
#include "net.h"
#include <fw89/picture.h>
#include "html.h"
#include "compact.h"
#include "macross.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

extern void ag_style(MaCrossView *, const char *);
extern int ag_links(MaCrossView *, int);
extern void ag_limit(void);
extern void ag_activate(int, const char *, bool);

#ifndef FIRST_LINK
#define FIRST_LINK "https://example.com/"
#endif
static const char home[] =
        "<html><head><style>"
        "body{margin:0;background:#f3f8f5;color:#163d33;font-family:sans-serif}"
        ".banner{background:#155849;color:white;padding:6px;font-weight:bold}"
        ".main{padding:6px}a{color:#005955;display:block;padding:4px 0}"
        ".help{border-top:1px solid #aec6ba;padding-top:6px;margin-top:6px}"
        "</style></head><body>"
        "<div class='banner'>0 &nbsp; Open address</div><div class='main'>"
        "<a href='" FIRST_LINK "'>Example</a>"
        "<a href='https://news.ycombinator.com/'>Hacker News</a>"
        "<a href='https://lite.cnn.com/'>CNN Lite</a>"
        "<a href='https://www.wikipedia.org/'>Wikipedia</a>"
        "<div class='help'>1 &nbsp; Fit width<br>2 / 8 &nbsp; Page up / down<br>4 / 6 &nbsp; "
        "Select link"
        "<br>5 &nbsp; Links<br>7 &nbsp; Text view"
#ifndef AGAVE_STATIC
        "<br>9 &nbsp; JavaScript</div>"
        "<p id='js'>Scripts off</p><script>document.getElementById('js').textContent='Scripts "
        "on'</script>"
#else
        "</div>"
#endif
        "</div></body></html>";

// A user stylesheet wins over the site's fixed dimensions, including inline styles.
// Stack table cells rather than shrinking their contents to unreadable columns.
static const char fit_css[] =
        "html,body {margin:0!important;padding:0!important;border:0!important}"
        "body {padding:3px!important}"
        "* {min-width:0!important;max-width:100%!important;width:auto!important;"
        "box-sizing:border-box!important;position:static!important;float:none!important;"
        "white-space:normal!important;word-wrap:break-word!important;overflow-wrap:anywhere!"
        "important;"
        "margin-left:0!important;margin-right:0!important;padding-left:0!important;padding-right:"
        "0!important;"
        "height:auto!important;max-height:none!important;overflow:visible!important}"
        "table,tbody,thead,tfoot,th,td,tr,caption,section,article,main,header,footer,nav,div,form,"
        "figure {display:block!important}"
        "tr{margin-bottom:4px!important}pre,code{white-space:pre-wrap!important;word-break:break-"
        "all!important}"
        "h1,h2,h3{font-size:120%!important;margin:4px 0!important}td a+a{margin-left:3px!important}"
        "li{list-style-position:inside!important}input,select,textarea {max-width:90%!important}"
        "script,style,head,template,[hidden]{display:none!important}";

static atomic_uint owned;
static struct page *active;
static MaCrossView *view;
static uint32_t until;
static int remaining;
static uint32_t resource_time;
uint32_t page_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000);
}
int page_interrupt(void) {
	return active->stop || active->cancel || (int32_t)(page_ms() - until) >= 0;
}
void status(struct page *p, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	pthread_mutex_lock(&p->lock);
	vsnprintf(p->status, sizeof(p->status), fmt, ap);
	pthread_mutex_unlock(&p->lock);
	va_end(ap);
}
static void forget_links(struct page *p) {
	while (p->count) {
		struct link *l = &p->links[--p->count];
		free(l->url);
		free(l->label);
		free(l->value);
	}
	p->focus = -1;
}
void page_link(const char *url, const char *label, int x, int y, int w, int h) {
	struct page *p = active;
	struct url u;
	if (!url || p->count >= MAX_LINKS || url_parse(&u, url) ||
	        (!strncasecmp(url, "javascript:", 11)))
		return;
	if (strncasecmp(url, "https://", 8) && strncasecmp(url, "http://", 7))
		return;
	struct link *l = &p->links[p->count];
	*l = (struct link){strdup(url), strndup(label && *label ? label : url, 100), x, y, w, h};
	if (!l->url || !l->label) {
		free(l->url);
		free(l->label);
		return;
	}
	p->count++;
}

int page_control(const char *label, const char *value, int kind, int x, int y, int w, int h) {
	struct page *p = active;
	if (p->count >= MAX_LINKS)
		return -1;
	struct link *l = &p->links[p->count];
	*l = (struct link){
	        NULL, strndup(label, 100), x, y, w, h, kind, strndup(value ? value : "", 1024)};
	if (!l->label || !l->value) {
		free(l->label);
		free(l->value);
		return -1;
	}
	return p->count++;
}
const char *page_storage_read(void) {
	return active->site_data && strcmp(active->address, HOME) ? sites_get(&active->origin) : NULL;
}
int page_storage_write(const char *json) {
	return page_storage_read() ? sites_put(&active->origin, json) : -1;
}
void page_form(const char *target, const char *method, const char *encoded) {
	struct page *p = active;
	if (!p->submitting || p->form_ready)
		return;
	p->form_rejected = true;
	struct url u;
	if (!target || !encoded || strlen(encoded) > FORM_MAX || url_parse(&u, target) ||
	        u.https != p->origin.https || strcasecmp(u.host, p->origin.host) ||
	        url_port(&u) != url_port(&p->origin))
		return;
	bool post = !strcasecmp(method, "POST");
	if (!post) {
		u.path[strcspn(u.path, "?")] = 0;
		if (strlen(u.path) + 1 + strlen(encoded) >= sizeof(u.path))
			return;
		strcat(u.path, "?");
		strcat(u.path, encoded);
	}
	char buf[URL_MAX * 2];
	url_text(&u, buf, sizeof(buf));
	if (strlen(buf) > URL_MAX)
		return;
	strcpy(p->requested, buf);
	if (post)
		strcpy(p->body, encoded);
	p->post = post;
	p->form_ready = true;
	p->form_rejected = false;
}
static bool image_progress(void *context, unsigned progress) {
	return !active->stop && !active->cancel;
}
bool page_image(const char *bytes, size_t n, unsigned char *dst, int *w, int *h) {
	if (!active->resources)
		return false;
	struct fw89_picture *image = NULL;
	struct fw89_picture_opts opts = {.max_w = active->w < 240 ? active->w - 8 : 232,
	        .max_h = 320,
	        .bg = 0xffffff,
	        .progress = image_progress};
	if (fw89_picture_open_mem(bytes, n, &opts, &image))
		return false;
	bool valid = image->w && image->h && image->w <= 240 && image->h <= 320;
	if (valid) {
		*w = image->w;
		*h = image->h;
		memcpy(dst, image->px, *w * *h * 2);
		printf("agave: image %dx%d\n", *w, *h);
	}
	fw89_picture_close(image);
	return valid;
}
// Restrict optional subrequests to a small number of same-origin style sheets
// scripts and pictures. Never allow an implicit HTTPS downgrade or a cross-origin redirect.
static int resource(const char *url, const char **bytes, const char **mime, int *http) {
	struct page *p = active;
	struct url u;
	if (!p->resources || remaining <= 0 || resource_time >= 30000 || !url ||
	        url_join(&u, &p->origin, url) || !strcmp(p->address, HOME))
		return -1;
	remaining--;
	struct fetch_result r = {0};
	uint32_t before = page_ms();
	status(p, "Loading resource");
	int err = download(p, &u, &r, 30000 - resource_time);
	uint32_t elapsed = page_ms() - before;
	until += elapsed;
	resource_time += elapsed;
	if (err || (!http && r.status != 200) || !r.body || r.truncated || r.shortened ||
	        r.len > 96 * 1024) {
		free(r.body);
		return -1;
	}
	if (http)
		*http = r.status;
	else if (!strncasecmp(r.content_type, "text/css", 8))
		*mime = "text/css";
	else if (p->script && (!strncasecmp(r.content_type, "application/javascript", 22) ||
	                              !strncasecmp(r.content_type, "text/javascript", 15)))
		*mime = "text/javascript";
	else if (!strncasecmp(r.content_type, "image/png", 9))
		*mime = "image/png";
	else if (!strncasecmp(r.content_type, "image/jpeg", 10))
		*mime = "image/jpeg";
	else if (!strncasecmp(r.content_type, "image/gif", 9))
		*mime = "image/gif";
	else if (!strncasecmp(r.content_type, "image/webp", 10))
		*mime = "image/webp";
	else {
		free(r.body);
		return -1;
	}
	free(p->sub);
	p->sub = r.body;
	*bytes = r.body;
	return r.len;
}
int page_resource(const char *url, const char **bytes, const char **mime) {
	return resource(url, bytes, mime, NULL);
}
int page_fetch(const char *url, const char **bytes, int *http) {
	if (!active->script)
		return -1;
	return resource(url, bytes, NULL, http);
}
static void clear_view(struct page *p) {
	engine_clear();
	view = NULL;
	forget_links(p);
	free(p->sub);
	p->sub = NULL;
	free(p->text);
	p->text = NULL;
}
static void reader(struct page *p, const char *reason) {
	printf("agave: fallback peak=%u\n", (unsigned)engine_peak());
	clear_view(p);
	if (!p->html) {
		status(p, "%s", reason);
		return;
	}
	struct html_links *links = calloc(1, sizeof(*links));
	size_t start = p->fit && !p->plain ? main_start(p->html, p->len) : 0;
	p->text = html_to_text(p->html + start, p->len - start, &p->origin, links, NULL, NULL);
	if (start && (!p->text || !*p->text)) {
		free(p->text);
		p->text = html_to_text(p->html, p->len, &p->origin, links, NULL, NULL);
	}
	if (links) {
		for (unsigned i = 0; i < links->count; i++)
			page_link(links->link[i].url, NULL, 0, 0, 0, 0);
		free(links);
	}
	if (!p->text || !*p->text) {
		free(p->text);
		p->text = strdup("No readable HTML. This site may require JavaScript.");
		status(p, "No readable text");
	} else {
		if (!p->count && !strchr(p->text, '\n') && strlen(p->text) < 100 &&
		        !strcmp(reason, "Text: empty layout")) {
			char *notice = malloc(180);
			if (notice) {
				snprintf(notice, 180, "%s\n\nLimited content. This site may require JavaScript.",
				        p->text);
				free(p->text);
				p->text = notice;
			}
		}
		status(p, "%s", reason);
	}
	printf("agave: reader %s\n", reason);
}
static bool direct_image(struct page *p, const struct fetch_result *r) {
	struct fw89_picture *pic = NULL;
	struct fw89_picture_opts opts = {
	        .max_w = p->w, .max_h = p->h, .bg = 0xffffff, .progress = image_progress};
	if (r->truncated || r->shortened || fw89_picture_open_mem(r->body, r->len, &opts, &pic))
		return false;
	if (pic->w > (unsigned)p->w || pic->h > (unsigned)p->h) {
		fw89_picture_close(pic);
		return false;
	}
	memset(p->back, 0, p->w * p->h * 2);
	int x = (p->w - pic->w) / 2, y = (p->h - pic->h) / 2;
	for (unsigned i = 0; i < pic->h; i++)
		memcpy(p->back + (i + y) * p->w + x, pic->px + i * pic->w, 2 * pic->w);
	static const char *const extensions[] = {
	        "bin", "jpg", "png", "gif", "webp", "bmp", "wbmp", "tga", "pnm", "ico"};
	strcpy(p->extension, pic->info.format < sizeof(extensions) / sizeof(extensions[0])
	                             ? extensions[pic->info.format]
	                             : "bin");
	printf("agave: picture %ux%u %s\n", (unsigned)pic->w, (unsigned)pic->h, p->extension);
	fw89_picture_close(pic);
	return true;
}
#ifdef AGAVE_VERIFY_SAVES
#include <zlib.h>
static void verify_file(const char *path) {
	int fd = fw89_fs_open(path, NULL, NULL);
	if (fd < 0)
		return;
	unsigned char buf[512];
	unsigned sum = 0, nbytes = 0;
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		sum = crc32(sum, buf, n);
		nbytes += n;
	}
	close(fd);
	if (!n)
		printf("agave: readback %u %08x\n", nbytes, sum);
}
#endif
static void save_file(struct page *p) {
	struct fetch_result r = {0};
	struct url u = p->origin;
	struct output out = {0};
	const char *data = p->html, *extension = p->picture ? p->extension : p->raw ? "txt" : "html";
	size_t len = p->len;
	int err = 0;
	bool fetch = p->cmd == DOWNLOAD;
	if (fetch) {
		p->post = false;
		err = url_parse(&u, p->requested);
		if (!err)
			err = download(p, &u, &r, 0);
		if (!err && (r.status != 200 || r.shortened || r.truncated))
			err = -EIO;
		data = r.body;
		len = r.len;
		extension = NULL;
	}
	if (!err && !*r.saved) {
		if (!data)
			err = -EIO;
		else
			err = output_begin(&out, &u, extension);
		if (!err) {
			for (size_t off = 0; off < len && !err; off += 4096) {
				if (p->cancel || p->stop) {
					err = -ECANCELED;
					break;
				}
				err = fw89_fs_write(out.file, data + off, len - off < 4096 ? len - off : 4096);
			}
			err = output_finish(&out, err);
			if (!err)
				strcpy(r.saved, out.path);
		}
	}
	if (!err) {
#ifdef AGAVE_VERIFY_SAVES
		verify_file(r.saved);
#endif
		status(p, "%s %s", !fetch && p->partial ? "Partial:" : "Saved", strrchr(r.saved, '/') + 1);
		printf("agave: saved %s bytes=%u\n", r.saved, (unsigned)len);
	} else {
		status(p, "%s",
		        p->cancel           ? "Cancelled"
		        : err == -ENOSPC    ? "Storage full"
		        : err == -ETIMEDOUT ? "Timed out"
		                            : "Save failed");
		printf("agave: save failed %d status=%d\n", err, r.status);
	}
	free(r.body);
}

static bool get_page(struct page *p) {
	struct url u;
	char address[URL_MAX + 1];
	strcpy(address, p->requested);
	struct fetch_result r = {0};
	if (!strcmp(address, HOME)) {
		url_parse(&u, "https://example.com/");
		r.body = strdup(home);
		r.len = strlen(home);
	} else {
		if (url_parse(&u, address)) {
			status(p, "Invalid address");
			return false;
		}
		int err = download(p, &u, &r, 0);
		if (!err && r.offer) {
			p->offer = true;
			status(p, "Download file?");
			return false;
		}
		if (!err && !r.len && r.status) {
			status(p, "HTTP %d: empty reply", r.status);
			printf("agave: failed empty status=%d\n", r.status);
			free(r.body);
			return false;
		}
		if (err || !r.body || !r.len) {
			printf("agave: failed err=%d tls=%d status=%d\n", err, r.tls_error, r.status);
			status(p, "%s",
			        p->cancel           ? "Cancelled"
			        : r.tls_error       ? "TLS failed"
			        : err == -EPERM     ? "Unsafe redirect"
			        : err == -ETIMEDOUT ? "Timed out"
			        : err == -ENOTCONN  ? "Disconnected"
			        : !err && !r.status ? "No server reply"
			                            : "Load failed");
			free(r.body);
			return false;
		}
		if (!strncasecmp(r.content_type, "image/", 6)) {
			if (!direct_image(p, &r)) {
				free(r.body);
				status(p, "Image unavailable");
				return false;
			}
		} else if (*r.content_type && strncasecmp(r.content_type, "text/", 5) &&
		           strncasecmp(r.content_type, "application/xhtml+xml", 21)) {
			free(r.body);
			status(p, "Use Download link");
			printf("agave: failed unsupported status=%d\n", r.status);
			return false;
		}
		url_text(&u, address, sizeof(address));
	}
	if (!r.body) {
		status(p, "Out of memory");
		return false;
	}
	p->raw = *r.content_type && strncasecmp(r.content_type, "text/html", 9) &&
	         strncasecmp(r.content_type, "application/xhtml+xml", 21);
	p->loaded = true;
	p->picture = !strncasecmp(r.content_type, "image/", 6);
	p->partial = r.truncated || r.shortened;
	p->images.count = 0;
	if (!p->raw)
		html_images(r.body, r.len, &u, &p->images);
	if (!p->post && strcmp(address, HOME) && r.status >= 200 && r.status < 300 &&
	        remember(&p->library, address))
		printf("agave: history write failed\n");
	p->shortened = r.shortened;
	free(p->html);
	p->html = r.body;
	p->len = r.len;
	p->origin = u;
	strcpy(p->address, address);
	snprintf(p->title, sizeof(p->title), "%.59s", !strcmp(address, HOME) ? "Agave" : u.host);
	if (r.status >= 400)
		snprintf(p->title, sizeof(p->title), "HTTP %d %.45s", r.status, u.host);
	if (r.truncated)
		strncat(p->title, " ...", sizeof(p->title) - strlen(p->title) - 1);
	printf("agave: response %d bytes=%u\n", r.status, (unsigned)p->len);
	return true;
}
static int bound(int n, int max) {
	return n <= 0 || max <= 0 ? 0 : n > max ? max : n;
}
static void paint(struct page *p) {
	MC_RECT r = {0, 0, p->w, p->h};
	MC_SIZE size = {0};
	macross_view_get_contents_size(view, &size);
	if (p->fit && size.w > p->w) {
		reader(p, "Text: wide page");
		return;
	}
	if (p->cmd == FOCUS && p->count) {
		p->focus = p->focus < 0 ? (p->dx < 0 ? p->count - 1 : 0)
		                        : (p->focus + p->count + p->dx) % p->count;
		struct link *l = &p->links[p->focus];
		p->x = l->x - 8;
		p->y = l->y - p->h / 3;
	} else if (p->cmd == MOVE) {
		p->focus = -1;
		p->x += p->dx;
		p->y += p->dy;
	}
	p->x = p->fit ? 0 : bound(p->x, size.w - p->w + 8);
	p->y = bound(p->y, size.h - p->h + 8);
	macross_view_set_position(view, p->x, p->y);
	macross_view_get_position(view, &p->x, &p->y);
	macross_view_update(view, &r);
	if ((p->cmd == OPEN || p->cmd == RENDER) && p->fit && !p->script && !p->resources) {
		// Exclude the scrollbar and page border from the blank-screen check.
		bool blank = true;
		for (int y = 2; blank && y < p->h - 2; y++)
			for (int x = 2; x < p->w - 8; x++)
				if (p->back[y * p->w + x] != p->back[2 * p->w + 2]) {
					blank = false;
					break;
				}
		if (blank) {
			reader(p, "Text: empty layout");
			return;
		}
	}
	if (p->focus >= 0) {
		struct link *l = &p->links[p->focus];
		int x = bound(l->x - p->x, p->w - 1), y = bound(l->y - p->y, p->h - 1);
		int end = bound(x + (l->w ? l->w : 40), p->w);
		for (int i = y; i < y + (l->h ? l->h : 14) && i < p->h; i++)
			for (int j = x; j < end; j++)
				p->back[i * p->w + j] ^= 0xffff;
	}
	if (p->cmd != TICK)
		printf("agave: paint %dx%d viewport=%dx%d xy=%d,%d links=%d fit=%d js=%d peak=%u\n", size.w,
		        size.h, p->w, p->h, p->x, p->y, p->count, p->fit, p->script,
		        (unsigned)engine_peak());
	status(p, "%s", p->focus >= 0 ? p->links[p->focus].label : p->title);
}
static void handle(struct page *p) {
	library_load(&p->library);
	if (p->cmd == BOOKMARK) {
		bool remove = collection_find(&p->library.marks, p->address) >= 0;
		int err = toggle_mark(&p->library, p->address);
		status(p, "%s", err ? "Bookmark failed" : remove ? "Bookmark removed" : "Bookmarked");
		printf("agave: bookmarks %u err=%d\n", p->library.marks.count, err);
		return;
	}
	if (p->cmd == CLEAR_RECENT) {
		int err = clear_recent(&p->library);
		status(p, "%s", err ? "Clear failed" : "History cleared");
		printf("agave: history cleared err=%d\n", err);
		return;
	}
	if (p->cmd == SAVE_PAGE || p->cmd == DOWNLOAD) {
		save_file(p);
		return;
	}
	if (p->cmd == CLEAR) {
		if (!sites_clear()) {
			status(p, "Could not clear data");
			return;
		}
		p->site_data = false;
	}
	if (p->site_data && !sites_load()) {
		p->site_data = false;
		status(p, "No storage memory");
	}
	if (p->cmd == OPEN) {
		p->post = false;
		if (!get_page(p))
			return;
	}
	if (!p->html)
		return;
	if (setjmp(escape)) {
		p->submitting = false;
		memset(p->input, 0, sizeof(p->input));
		memset(p->body, 0, sizeof(p->body));
		reader(p, "Text: page limit");
		return;
	}
	until = page_ms() + 2500;
	if (view && (p->cmd == ACTIVATE || p->cmd == TICK)) {
		int index = p->focus;
		if (p->cmd == ACTIVATE) {
			index = p->dx;
			if (index < 0 || index >= p->count || !p->links[index].kind)
				return;
			p->submitting = true;
			p->form_ready = false;
			p->form_rejected = false;
			ag_activate(index, p->dy == 1 ? p->input : NULL, p->dy == 2);
			p->submitting = false;
			memset(p->input, 0, sizeof(p->input));
		} else {
			p->ticks--;
			until = page_ms() + 250;
		}
		macross_event_dispatch();
		if (p->cmd == ACTIVATE && p->form_ready) {
			bool loaded = get_page(p);
			memset(p->body, 0, sizeof(p->body));
			p->post = false;
			if (!loaded)
				return;
			p->cmd = OPEN;
			until = page_ms() + 2500;
		} else {
			macross_view_reflow(view);
			forget_links(p);
			ag_links(view, p->fit ? p->h : 0);
			p->focus = index < p->count ? index : -1;
			paint(p);
			if (p->form_rejected) {
				status(p, "Form blocked");
				p->form_rejected = false;
			}
			return;
		}
	}
	if (p->cmd == OPEN || p->cmd == RENDER || p->cmd == CLEAR) {
		clear_view(p);
		p->x = p->y = 0;
		p->ticks = 0;
		if (p->picture) {
			status(p, "Image: %s", p->title);
			return;
		}
		if (p->raw) {
			p->text = strdup(p->html);
			status(p, p->text ? "Plain text" : "Out of memory");
			printf("agave: plain text\n");
			return;
		}
		if (p->plain || p->shortened) {
			reader(p, p->plain ? "Text view" : "Text: large page");
			return;
		}
		status(p, "Rendering");
		engine_begin();
		if (macross_initialize(PIXEL_FORMAT_RGB16, p->w, p->h))
			ag_abort();
		ag_limit();
		MC_CONFIG cfg = {0};
		macross_get_config(&cfg);
		cfg.enable_javascript = p->script;
		cfg.autoload_images = p->resources;
		cfg.enable_cookies = 0;
		cfg.enable_plugin = 0;
		cfg.block_popup = 1;
		cfg.scrollbar_width = 6;
		cfg.fontsize = p->w < 180 ? 12 : 15;
		cfg.fixed_fontsize = cfg.fontsize;
		macross_set_config(&cfg);
		view = macross_view_create((void *)p->back, p->w, p->h, p->w * 2, NULL);
		if (!view)
			ag_abort();
		remaining = 6;
		resource_time = 0;
		// Keep the original body for toggling JS, resources or original layout.
		char *simple = NULL;
		if (p->fit && !p->script && !p->resources && p->len >= 8192 && strcmp(p->address, HOME)) {
			simple = ag_malloc(p->len + 1);
			compact_html(simple, p->html, p->len);
		}
		if (macross_view_load_html(view, simple ? simple : p->html,
		            !strcmp(p->address, HOME) ? "https://example.com/" : p->address))
			ag_abort();
		ag_free(simple); // WebView has copied the document into SharedBuffer.
		for (int i = 0; i < 24; i++) {
			if (p->cancel || p->stop)
				ag_abort();
			usleep(10000);
			macross_event_dispatch();
		}
		if (p->fit && strcmp(p->address, HOME)) {
			macross_view_set_rendering_mode(view, MC_RENDERING_SMARTFIT, p->w - 6);
			ag_style(view, fit_css);
		}
		macross_view_reflow(view);
		p->y = ag_links(view, p->fit ? p->h : 0);
		p->ticks = p->script && strcmp(p->address, HOME) ? 30 : 0;
	}
	if (view)
		paint(p);
}
static void *worker(void *arg) {
	struct page *p = arg;
	active = p;
	pthread_mutex_lock(&p->lock);
	for (;;) {
		while (p->cmd == IDLE && !p->stop)
			pthread_cond_wait(&p->ready, &p->lock);
		if (p->stop)
			break;
		pthread_mutex_unlock(&p->lock);
		handle(p);
		if (p->cmd != TICK)
			sites_save();
		pthread_mutex_lock(&p->lock);

		p->cmd = IDLE;
		p->changed = true;
	}
	pthread_mutex_unlock(&p->lock);
	clear_view(p);
	sites_session_end();
	free(p->html);
	free(p->back);
	pthread_mutex_destroy(&p->lock);
	pthread_cond_destroy(&p->ready);
	free(p);
	active = NULL;
	owned = false;
	return NULL;
}
int worker_start(struct page *p) {
	if (atomic_exchange(&owned, true))
		return -EBUSY;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setstacksize(&a, 128 * 1024);
	pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
	pthread_attr_setschedpolicy(&a, SCHED_FIFO);
	struct sched_param sp = {.sched_priority = 80};
	pthread_attr_setschedparam(&a, &sp);

	pthread_mutex_init(&p->lock, NULL);
	pthread_cond_init(&p->ready, NULL);
	int err = pthread_create(&p->worker, &a, worker, p);
	pthread_attr_destroy(&a);
	if (err) {
		owned = false;
		pthread_mutex_destroy(&p->lock);
		pthread_cond_destroy(&p->ready);
	}
	return -err;
}
void worker_close(struct page *p) {
	// Installed modules lose their writable mapping as soon as destroy returns.
	pthread_t tid = p->worker;
	pthread_mutex_lock(&p->lock);
	p->stop = true;
	pthread_cond_signal(&p->ready);
	pthread_mutex_unlock(&p->lock);
	pthread_join(tid, NULL);
}
