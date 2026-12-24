// SPDX-License-Identifier: MIT
#include "net.h"
#include <fw89/picture.h>
#include "html.h"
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
extern void ag_links(MaCrossView *);
extern void ag_limit(void);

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
        "margin-left:0!important;margin-right:0!important;padding-left:2px!important;padding-right:"
        "2px!important;"
        "height:auto!important;max-height:none!important;overflow:visible!important}"
        "table,tbody,thead,tfoot,th,td,tr,caption,section,article,main,header,footer,nav,div,form,"
        "figure {display:block!important}"
        "tr{margin-bottom:4px!important}pre,code{white-space:pre-wrap!important;word-break:break-"
        "all!important}"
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
int page_resource(const char *url, const char **bytes, const char **mime) {
	struct page *p = active;
	struct url u;
	if (!p->resources || remaining <= 0 || resource_time >= 30000 || !url || url_parse(&u, url) ||
	        !strcmp(p->address, HOME))
		return -1;
	remaining--;
	struct fetch_result r = {0};
	uint32_t before = page_ms();
	status(p, "Loading resource");
	int err = download(p, &u, &r, true);
	uint32_t elapsed = page_ms() - before;
	until += elapsed;
	resource_time += elapsed;
	if (err || r.status != 200 || !r.body || r.truncated || r.len > 96 * 1024) {
		free(r.body);
		return -1;
	}
	if (!strncasecmp(r.content_type, "text/css", 8))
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
	clear_view(p);
	if (!p->html) {
		status(p, "%s", reason);
		return;
	}
	struct html_links *links = calloc(1, sizeof(*links));
	p->text = html_to_text(p->html, p->len, &p->origin, links, NULL, NULL);
	if (links) {
		for (unsigned i = 0; i < links->count; i++)
			page_link(links->link[i].url, NULL, 0, 0, 0, 0);
		free(links);
	}
	if (!p->text || !*p->text)
		status(p, "No readable text");
	else
		status(p, "%s", reason);
	printf("agave: reader %s\n", reason);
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
		int err = download(p, &u, &r, false);
		if (err || !r.body || !r.len) {
			status(p, "%s",
			        p->cancel       ? "Cancelled"
			        : r.tls_error   ? "TLS failed"
			        : err == -EPERM ? "Unsafe redirect"
			                        : "Load failed");
			free(r.body);
			return false;
		}
		if (*r.content_type && strncasecmp(r.content_type, "text/", 5) &&
		        strncasecmp(r.content_type, "application/xhtml+xml", 21)) {
			free(r.body);
			status(p, "Unsupported file");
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
	if (p->focus >= 0) {
		struct link *l = &p->links[p->focus];
		int x = bound(l->x - p->x, p->w - 1), y = bound(l->y - p->y, p->h - 1);
		int end = bound(x + (l->w ? l->w : 40), p->w);
		for (int i = y; i < y + (l->h ? l->h : 14) && i < p->h; i++)
			for (int j = x; j < end; j++)
				p->back[i * p->w + j] ^= 0xffff;
	}
	printf("agave: paint %dx%d viewport=%dx%d xy=%d,%d links=%d fit=%d js=%d peak=%u\n", size.w,
	        size.h, p->w, p->h, p->x, p->y, p->count, p->fit, p->script, (unsigned)engine_peak());
	status(p, "%s", p->focus >= 0 ? p->links[p->focus].label : p->title);
}
static void handle(struct page *p) {
	if (p->cmd == OPEN && !get_page(p))
		return;
	if (!p->html)
		return;
	if (setjmp(escape)) {
		reader(p, "Text: page limit");
		return;
	}
	until = page_ms() + 2500;
	if (p->cmd == OPEN || p->cmd == RENDER) {
		clear_view(p);
		p->x = p->y = 0;
		if (p->raw) {
			p->text = strdup(p->html);
			status(p, p->text ? "Plain text" : "Out of memory");
			printf("agave: plain text\n");
			return;
		}
		if (p->plain) {
			reader(p, "Text view");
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
		if (macross_view_load_html(
		            view, p->html, !strcmp(p->address, HOME) ? "https://example.com/" : p->address))
			ag_abort();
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
		ag_links(view);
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
		pthread_mutex_lock(&p->lock);

		p->cmd = IDLE;
		p->changed = true;
	}
	pthread_mutex_unlock(&p->lock);
	clear_view(p);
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
