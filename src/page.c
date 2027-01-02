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
extern bool ag_timer_due(void);
extern bool ag_loading(MaCrossView *);

extern void ag_image_links(MaCrossView *);
extern void ag_limit(void);
extern void ag_activate(int, const char *, bool, int);

#ifndef FIRST_LINK
// The root page is an empty document that needs its script bundle to redirect here.
#define FIRST_LINK "https://siepatch.dev/docs/"
#endif
// A link's whole text is its label in the title and the link list, so the icons and
// descriptions are generated content.
static const char home[] =
        "<html><head><style>"
        "body{margin:0;background:#e6efea;color:#163d33;font-family:sans-serif;font-size:12px}"
        "b{display:inline-block;background:#155849;color:#fff;text-align:center;width:32px;"
        "margin-right:8px;-webkit-border-radius:3px}"
        "a{display:block;margin:5px 6px 0;padding:4px;background:#fff;border:1px solid #bdd0c6;"
        "color:#0b4a3e;font-size:16px;font-weight:bold;text-decoration:none}"
        "a:before{float:left;width:32px;line-height:32px;margin-right:8px;color:#fff;"
        "text-align:center}"
        "a:after{display:block;color:#566e65;font-size:12px;font-weight:normal}"
        "#s:before{content:'S';background:#00838a}#s:after{content:'Siemens Mobile Wiki'}"
        "#f:before{content:'89';background:#155849}#f:after{content:'Firmware and apps'}"
        "#w:before{content:'W';background:#3c4043}#w:after{content:'The free encyclopedia'}"
        "#h:before{content:'Y';background:#e65c00}#h:after{content:'Technology news'}"
        ".keys{padding:8px 6px 4px}.keys div{padding:2px 0}"
        "@media screen and (max-width:180px){"
        "a{margin:2px 2px 0;padding:1px;font-size:11px;line-height:16px}"
        "a:before{width:16px;line-height:16px;margin-right:4px}a:after{display:none}"
        "body{font-size:11px}.keys{padding:4px 3px}.keys div{padding:1px 0}"
        "b{width:30px;margin-right:5px}}"
        "</style></head><body>"
        "<div class='keys'><div><b>0</b> Enter URL</div><div><b>1</b> Download link</div>"
        "<div><b>2 / 8</b> Page up / down</div><div><b>4 / 6</b> Select link</div>"
        "<div><b>5</b> Links</div><div><b>7</b> Text view</div>"
        "<div><b>9</b> JavaScript: <span id='js'>off</span></div></div>"
        "<a id='s' href='" FIRST_LINK "'>siepatch.dev</a>"
        "<a id='f' href='https://fw89.siepatch.dev/'>fw89.siepatch.dev</a>"
        "<a id='w' href='https://www.wikipedia.org/'>Wikipedia</a>"
        "<a id='h' href='https://news.ycombinator.com/'>Hacker News</a>"
        "<script>document.getElementById('js').textContent='on'</script>"
        "</body></html>";

// A user stylesheet wins over the site's fixed dimensions, including inline styles.
// Stack table cells rather than shrinking their contents to unreadable columns.
static const char fit_css[] =
        "html,body {margin:0!important;padding:0!important;border:0!important}"
        "body {display:block!important;padding:3px!important}"
        "*{box-shadow:none!important;text-shadow:none!important;transform:none!important;"
        "border-radius:0!important}"
        "a,span{padding-top:0!important;padding-bottom:0!important}"
        "iframe{display:none!important}"
        "* {min-width:0!important;max-width:100%!important;width:auto!important;"
        "box-sizing:border-box!important;position:static!important;float:none!important;"
        "white-space:normal!important;word-wrap:break-word!important;overflow-wrap:anywhere!"
        "important;"
        "margin-left:0!important;margin-right:0!important;padding-left:0!important;padding-right:"
        "0!important;"
        "height:auto!important;max-height:none!important;overflow:visible!important}"
        "table,tbody,thead,tfoot,th,td,tr,caption,section,article,main,header,footer,nav,form,"
        "figure {display:block!important}"
        "tr{margin-bottom:4px!important}pre,code{white-space:pre-wrap!important;word-break:break-"
        "all!important}"
        "h1,h2,h3{font-size:120%!important;margin:4px 0!important}td a+a{margin-left:3px!important}"
        "li{list-style-position:inside!important}input,select,textarea {max-width:90%!important}"
        "input[type=checkbox],input[type=radio]{width:14px!important;height:14px!important}"
        "script,style,head,template,[hidden]{display:none!important}";

static atomic_uint owned;
static struct page *active;
static MaCrossView *view;
bool release_cached_page(void) {
	return active && history_evict(active);
}
bool ag_fit_width(void) {
	return active->fit;
}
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
void progress(struct page *p, const char *label, uint32_t n, uint32_t total) {
	pthread_mutex_lock(&p->lock);
	snprintf(p->status, sizeof(p->status), "%s", label);
	p->received = total && n > total ? total : n;
	p->total = total;
	pthread_mutex_unlock(&p->lock);
}
void status(struct page *p, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	pthread_mutex_lock(&p->lock);
	p->received = p->total = 0;
	vsnprintf(p->status, sizeof(p->status), fmt, ap);
	pthread_mutex_unlock(&p->lock);
	va_end(ap);
}
static void forget_links(struct page *p) {
	p->fragments_used = 0;
	while (p->count) {
		struct link *l = &p->links[--p->count];
		free(l->url);
		free(l->label);
		free(l->value);
		while (l->choice_count)
			free(l->choices[--l->choice_count].label);
		free(l->choices);
	}
	p->focus = -1;
}
void page_fragment(int x, int y, int w, int h) {
	struct page *p = active;
	if (p->fragments_used == sizeof(p->fragments) / sizeof(p->fragments[0]))
		return;
	struct link *l = &p->links[p->count - 1];
	if (!l->lines)
		l->first = p->fragments_used;
	l->lines++;
	p->fragments[p->fragments_used++] = (struct fragment){x, y, w, h};
}
int page_link(const char *url, const char *label, int x, int y, int w, int h, bool image) {
	struct page *p = active;
	struct url u;
	if (!url || p->count >= MAX_LINKS || url_parse(&u, url) ||
	        (!strncasecmp(url, "javascript:", 11)))
		return 0;
	if (strncasecmp(url, "https://", 8) && strncasecmp(url, "http://", 7))
		return 0;
	struct link *l = &p->links[p->count];
	*l = (struct link){strdup(url), strndup(label && *label ? label : url, 100), x, y, w, h};
	l->image = image;
	if (!l->url || !l->label) {
		free(l->url);
		free(l->label);
		return 0;
	}
	p->count++;
	return 1;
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
// Snapshot labels on the worker. The list never reads the live DOM.
bool page_choice(int control, unsigned index, const char *label, bool selected) {
	struct link *l = &active->links[control];
	unsigned n = l->choice_count;
	if (n % 16 == 0) {
		struct choice *choices = realloc(l->choices, (n + 16) * sizeof(*choices));
		if (!choices)
			return false;
		l->choices = choices;
	}
	char *copy = strndup(label && *label ? label : "(empty)", 192);
	if (!copy)
		return false;
	l->choices[n] = (struct choice){copy, index, selected};
	if (selected)
		l->selected = n;
	l->choice_count++;
	return true;
}
const char *page_storage_read(void) {
	return active->site_data && strcmp(active->address, HOME) ? sites_get(&active->origin) : NULL;
}
int page_storage_write(const char *json) {
	return page_storage_read() ? sites_put(&active->origin, json) : -1;
}
static void form_request(const char *target, const char *method, const char *encoded, bool location) {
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
	if (!post && !location) {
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
void page_form(const char *target, const char *method, const char *encoded) {
	form_request(target, method, encoded, false);
}
bool page_location(const char *target) {
	if (!active->submitting)
		return false;
	form_request(target, "GET", "", true);
	return true;
}
static bool image_progress(void *context, unsigned permille) {
	progress(active, "Decoding image", permille, 1000);
	return !active->stop && !active->cancel;
}
static int open_picture(const char *bytes, size_t len, const struct fw89_picture_opts *opts,
        struct fw89_picture **out) {
	int err;
	do {
		err = fw89_picture_open_mem(bytes, len, opts, out);
	} while (err == -ENOMEM && release_cached_page());
	return err;
}
static struct asset *lookup(const char *address, bool image) {
	struct asset_set *set = &active->assets;
	for (unsigned i = 0; i < set->count; i++)
		if ((!strncasecmp(set->items[i].mime, "image/", 6)) == image &&
		        !strcmp(set->items[i].address, address))
			return &set->items[i];
	return NULL;
}

static void retain(const char *address, const struct fetch_result *r) {
	struct asset_set *set = &active->assets;
	if (set->count == 12 || !r->len || r->no_store || active->site_data)
		return;
	// Prefer keeping source bytes over re-fetching them on slow connections.
	for (unsigned i = 0; i < set->count && r->len > 256 * 1024 - set->bytes; i++) {
		struct asset *old = &set->items[i];
		if (old->pixels) {
			set->bytes -= old->w * old->h * 2;
			free(old->pixels);
			old->pixels = NULL;
		}
	}
	if (r->len > 256 * 1024 - set->bytes)
		return;
	struct asset *a = &set->items[set->count];
	a->address = strdup(address);
	if (!a->address)
		return;
	a->bytes = malloc(r->len);
	if (!a->bytes) {
		free(a->address);
		return;
	}
	memcpy(a->bytes, r->body, r->len);
	strcpy(a->mime, r->content_type);
	a->len = r->len;
	set->bytes += r->len;
	set->count++;
}

// A page-limit longjmp during frame allocation also reaches clear_view,
// which releases the firmware handle before discarding the renderer.
static struct fw89_picture *decoded;
void page_image_close(void) {
	if (decoded) {
		fw89_picture_close(decoded);
		decoded = NULL;
	}
}
const void *page_image(const char *bytes, size_t n, int *w, int *h) {
	struct asset_set *set = &active->assets;
	if (!active->inline_images)
		return NULL;
	struct asset *match = NULL;
	for (unsigned i = 0; i < set->count; i++) {
		if (set->items[i].len == n && !memcmp(set->items[i].bytes, bytes, n)) {
			match = &set->items[i];
			break;
		}
	}
	const void *src;
	if (match && match->pixels) {
		*w = match->w;
		*h = match->h;
		src = match->pixels;
	} else {
		struct fw89_picture_opts opts = {.max_w = active->w < 240 ? active->w - 8 : 232,
		        .max_h = active->h,
		        .bg = 0xffffff,
		        .progress = image_progress};
		if (open_picture(bytes, n, &opts, &decoded))
			return NULL;
		if (!decoded->w || !decoded->h || decoded->w > (unsigned)active->w ||
		        decoded->h > (unsigned)active->h) {
			page_image_close();
			return NULL;
		}
		*w = decoded->w;
		*h = decoded->h;
		src = decoded->px;
		size_t size = decoded->w * decoded->h * 2;
		if (match && size <= 256 * 1024 - set->bytes && (match->pixels = malloc(size))) {
			memcpy(match->pixels, src, size);
			match->w = *w;
			match->h = *h;
			set->bytes += size;
		}
	}
	printf("agave: image %dx%d%s\n", *w, *h, decoded ? "" : " cached");
	return src;
}

// WebCore owns the handle and its client until delivery or engine_clear().
// Only the page worker starts and joins transfers. The UI checks readiness
// at an idle boundary, when the worker cannot change the current request.
extern void ag_image_done(void *, const char *, const char *, int);
static struct {
	void *handle;
	struct url url;
	char *original;
	unsigned redirects;
	bool retried;
} pictures[6];
static unsigned first_pic, num_pics;
static fetch *transfer;
static struct fetch_result pic_result;

static void start_picture(void) {
	while (first_pic < num_pics) {
		int err;
		do {
			transfer = fetch_start(&pictures[first_pic].url, NULL, "", RESOURCE_REQUEST, NULL, 80, &err);
		} while (!transfer && err == -ENOMEM && release_cached_page());
		if (transfer)
			return;
		ag_image_done(pictures[first_pic++].handle, NULL, NULL, -1);
	}
}

bool image_ready(void) {
	if (!transfer)
		return false;
	struct fetch_progress state;
	fetch_get(transfer, &state);
	// fetch already enforces an idle timeout. Allow slow GPRS transfers
	// to finish as long as data keeps arriving.
	if (state.bytes > 192 * 1024 || state.total > 192 * 1024)
		fetch_cancel(transfer);
	return state.finished;
}

static void finish_picture(void) {
	struct fetch_result *r = &pic_result;
	int err = fetch_finish(transfer, r);
	transfer = NULL;
	struct url next, *url = &pictures[first_pic].url;
	if (!err && r->status >= 300 && r->status < 400 && *r->location && !r->location_long &&
	        pictures[first_pic].redirects++ < 5 && !url_join(&next, url, r->location) &&
	        (!url->https || next.https)) {
		free(r->body);
		r->body = NULL;
		*url = next;
		start_picture();
		return;
	}
	// Restart a lost image GET once. Never feed a partial bitmap to WebCore.
	if (!pictures[first_pic].retried && !active->cancel && !active->stop &&
	        (err == -ECONNRESET || err == -EPIPE || err == -ENOTCONN || err == -ETIMEDOUT ||
	                (!err && (!r->status || (r->status == 200 && r->truncated &&
	                        r->len <= 192 * 1024 && r->content_length <= 192 * 1024))))) {
		pictures[first_pic].retried = true;
		free(r->body);
		r->body = NULL;
		printf("agave: retry image\n");
		start_picture();
		return;
	}
	bool valid = !err && r->status == 200 && r->body && !r->truncated &&
	             !strncasecmp(r->content_type, "image/", 6) && !fetch_unpack(r) && !r->truncated &&
	             r->len && r->len <= 192 * 1024;
	if (!valid)
		printf("agave: image failed err=%d status=%d bytes=%u\n", err, r->status, (unsigned)r->len);
	if (valid && pictures[first_pic].original)
		retain(pictures[first_pic].original, r);
	void *h = pictures[first_pic++].handle;
	ag_image_done(h, r->body, r->content_type, valid ? (int)r->len : -1);
	free(r->body);
	r->body = NULL;
	start_picture();
}

int page_queue_image(void *h, const char *address) {
#ifdef AGAVE_OFFLINE
	return -1;
#endif
	struct url url;
	if (!active->inline_images || num_pics == 6 || !strcmp(active->address, HOME) ||
	        url_join(&url, &active->origin, address) || (active->origin.https && !url.https))
		return -1;
	struct asset *a = lookup(address, true);
	if (a) {
		ag_image_done(h, a->bytes, a->mime, a->len);
		return 0;
	}
	pictures[num_pics].original = strdup(address);
	pictures[num_pics].url = url;
	pictures[num_pics].redirects = 0;
	pictures[num_pics].retried = false;
	pictures[num_pics++].handle = h;
	if (!transfer)
		start_picture();
	return 0;
}

static void discard_pictures(void) {
	if (transfer) {
		fetch_cancel(transfer);
		fetch_finish(transfer, &pic_result);
		transfer = NULL;
	}
	free(pic_result.body);
	pic_result.body = NULL;
	while (num_pics)
		free(pictures[--num_pics].original);
	first_pic = 0;
}

static int resource(const char *url, const char **bytes, const char **mime, int *http, bool style) {
	struct page *p = active;
	struct url u;
	if (!(style ? p->styles : p->resources && p->script) || remaining <= 0 ||
	        resource_time >= 30000 || !url || url_join(&u, &p->origin, url) ||
	        !strcmp(p->address, HOME))
		return -1;
	if (style) {
		struct asset *a = lookup(url, false);
		if (a) {
			*mime = "text/css";
			*bytes = a->bytes;
			return a->len;
		}
	}
	remaining--;
	p->resource_no = 6 - remaining;
	struct fetch_result r = {0};
	uint32_t before = page_ms();
	status(p, "Loading resource");
	int err = download(p, &u, &r, 30000 - resource_time);
	uint32_t elapsed = page_ms() - before;
	until += elapsed;
	resource_time += elapsed;
	if ((style && strncasecmp(r.content_type, "text/css", 8)) || err ||
	        (!http && r.status != 200) || !r.body || r.truncated || r.shortened ||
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
	else {
		free(r.body);
		return -1;
	}
	if (style)
		retain(url, &r);
	free(p->sub);
	p->sub = r.body;
	*bytes = r.body;
	return r.len;
}
int page_resource(const char *url, const char **bytes, const char **mime, bool style) {
	return resource(url, bytes, mime, NULL, style);
}
int page_fetch(const char *url, const char **bytes, int *http) {
	if (!active->script)
		return -1;
	return resource(url, bytes, NULL, http, false);
}
static void reset_history(void);
static void clear_view(struct page *p) {
	reset_history();
	page_image_close();
	discard_pictures();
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
			page_link(links->link[i].url, NULL, 0, 0, 0, 0, false);
		free(links);
	}
	if (!p->text) {
		p->text = strdup("Not enough memory to show this page. Close other apps and try again.");
		status(p, "Out of memory");
	} else if (!*p->text) {
		free(p->text);
		p->text = strdup("No readable HTML. This site may require JavaScript.");
		status(p, "No readable text");
	} else {
		if (!p->count && !strcmp(reason, "Text: empty layout") && strlen(p->text) < 256) {
			const char *hint = NULL;
			if (p->script && (strstr(p->html, "type=\"module\"") ||
			        strstr(p->html, "type='module'")))
				hint = "Agave cannot run JavaScript modules on this page.";
			else if (!strchr(p->text, '\n'))
				hint = "Limited content. This site may require JavaScript.";
			if (hint) {
				size_t size = strlen(p->text) + strlen(hint) + 3;
				char *notice = malloc(size);
				if (notice) {
					snprintf(notice, size, "%s\n\n%s", p->text, hint);
					free(p->text);
					p->text = notice;
				}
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
	if (r->truncated || r->shortened || open_picture(r->body, r->len, &opts, &pic))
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
void verify_file(const char *path) {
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
#else
void verify_file(const char *path) {
}
#endif
static void save_file(struct page *p) {
	struct output out = {0};
	const char *extension = p->picture ? p->extension : p->raw ? "txt" : "html";
	int err = p->html ? output_begin(&out, &p->origin, extension) : -EIO;
	for (size_t off = 0; off < p->len && !err; off += 4096) {
		if (p->cancel || p->stop) {
			err = -ECANCELED;
			break;
		}
		err = output_write(&out, p->html + off, p->len - off < 4096 ? p->len - off : 4096);
	}
	err = output_finish(&out, err);
	if (!err) {
		verify_file(out.path);
		status(p, "%s %s", p->partial ? "Partial:" : "Saved", strrchr(out.path, '/') + 1);
		printf("agave: saved %s bytes=%u\n", out.path, (unsigned)p->len);
	} else {
		status(p, "%s", p->cancel ? "Cancelled" : err == -ENOSPC ? "Storage full" : "Save failed");
		printf("agave: save failed %d\n", err);
	}
}

static bool failure(struct page *p, const char *reason) {
	if (!p->cancel) {
		p->failed_post = p->post;
		snprintf(p->error, sizeof(p->error), "%s\n\n%s%s%s%s%s", reason,
		        *p->status ? "Last step: " : "", p->status, *p->status ? "\n\n" : "",
		        p->post ? "Check whether the form arrived before sending it again.\n\n" : "",
		        p->requested);
	}
	return false;
}

static bool network_failure(struct page *p, const struct fetch_result *r, int err) {
	if (r->tls_error)
		return failure(p, *r->tls_text ? r->tls_text : "Could not establish a secure connection.");
	switch (err) {
		case 0:
			return failure(p, "The server closed the connection without sending a page.");
		case -ENOTCONN:
		case -ECONNRESET:
		case -EPIPE:
			return failure(p, "Disconnected. The connection closed before the page finished "
			                  "loading. Check your signal and try again.");
		case -EPERM:
			return failure(p, "Blocked an unsafe redirect.");
		case -ELOOP:
			return failure(p, "Too many redirects.");
		case -ENOENT:
			return failure(p, "Could not find the host address.");
		case -ETIMEDOUT:
			return failure(p, "The connection timed out.");
		case -ENOMEM:
			return failure(p, "Not enough memory to load the page.");
		case -ECONNREFUSED:
			return failure(p, "The server refused the connection.");
		case -ENETUNREACH:
			return failure(p, "The network is unreachable.");
		case -ENOTSUP:
			return failure(p, "Unsupported response encoding.");
		case -EIO:
			return failure(p, "The response was incomplete or invalid.");
		default: {
			char reason[80];
			snprintf(reason, sizeof(reason), "Could not load the page (error %d).", err);
			return failure(p, reason);
		}
	}
}

static bool get_page(struct page *p) {
	struct url u;
	char address[URL_MAX + 1];
	strcpy(address, p->requested);
	struct fetch_result r = {0};
	p->restored = false;
	if (!strcmp(address, HOME)) {
		url_parse(&u, "https://example.com/");
		r.body = strdup(home);
		r.len = strlen(home);
	} else {
		if (url_parse(&u, address)) {
			return failure(p, "Invalid page address.");
		}
		struct back_entry *entry = p->navigation == POP && p->depth && !p->site_data
		        ? &p->history[p->depth - 1] : NULL;
		int err = 0;
		if (entry && entry->body && !strcmp(entry->address, address)) {
			p->restored = true;
			r.body = entry->body;
			entry->body = NULL;
			r.len = entry->len;
			r.status = 200;
			strcpy(r.content_type, entry->picture ? "image/*" : entry->raw ? "text/plain" : "text/html");
			printf("agave: back cache hit bytes=%u\n", (unsigned)r.len);
		} else {
			history_trim(p, false);
			err = download(p, &u, &r, 0);
		}
		if (!err && r.offer) {
			p->offer = true;
			status(p, "Download file?");
			return false;
		}
		if (!err && !r.len && r.status) {
			char reason[64];
			snprintf(reason, sizeof(reason), "HTTP %d. The server returned an empty page.",
			        r.status);
			free(r.body);
			return failure(p, reason);
		}
		if (err || !r.body || !r.len) {
			printf("agave: failed err=%d tls=%d status=%d\n", err, r.tls_error, r.status);
			free(r.body);
			return network_failure(p, &r, err);
		}
		if (!strncasecmp(r.content_type, "image/", 6)) {
			if (!direct_image(p, &r)) {
				free(r.body);
				return failure(p, "Could not decode the image.");
			}
		} else if (*r.content_type && strncasecmp(r.content_type, "text/", 5) &&
		           strncasecmp(r.content_type, "application/xhtml+xml", 21)) {
			free(r.body);

			printf("agave: failed unsupported status=%d\n", r.status);
			return failure(p, "Unsupported format. Use Download link to save the file.");
		}
		url_text(&u, address, sizeof(address));
	}
	if (!r.body) {
		return failure(p, "Insufficient memory.");
	}
	history_commit(p, address);
	p->cacheable = !p->post && !p->site_data && !r.no_store && r.status == 200 &&
	        !r.truncated && !r.shortened && !r.interrupted;
	p->raw = *r.content_type && strncasecmp(r.content_type, "text/html", 9) &&
	         strncasecmp(r.content_type, "application/xhtml+xml", 21);
	status(p, "Reading document");
	p->loaded = true;
	p->picture = !strncasecmp(r.content_type, "image/", 6);
	p->partial = r.truncated || r.shortened;
	p->images.count = 0;
	if (!p->raw)
		html_images(r.body, r.len, &u, &p->images);
	if (!p->post && strcmp(address, HOME) && r.status >= 200 && r.status < 300 &&
	        remember(&p->library, address))
		printf("agave: history write failed\n");
	p->interrupted = r.interrupted;
	p->shortened = r.shortened || r.interrupted;
	p->html = r.body;
	p->len = r.len;
	p->origin = u;
	strcpy(p->address, address);
	snprintf(p->title, sizeof(p->title), "%.59s", !strcmp(address, HOME) ? "Agave Browser" : u.host);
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
float ag_font_limit(void) {
	return active->w < 180 ? 13.f : 16.f;
}

// Only the outer, non-fixed Fit view uses this cache. Store the departing
// strip before WebCore paints. The ring spans a viewport plus eight steps,
// so outgoing and incoming strips never alias, even during page jumps.
#define HISTORY_ROWS (8 * 36)
static struct {
	uint16_t *rows;
	int above, below, edge;
	bool restored;
} history;
static void reset_history(void) {
	free(history.rows);
	memset(&history, 0, sizeof(history));
}
static void transfer_rows(int y, int count, uint16_t *screen, bool save) {
	int capacity = active->h + HISTORY_ROWS;
	int row = y % capacity;
	while (count) {
		int n = count < capacity - row ? count : capacity - row;
		uint16_t *cache = history.rows + row * active->w;
		size_t bytes = n * active->w * sizeof(*screen);
		if (save)
			memcpy(cache, screen, bytes);
		else
			memcpy(screen, cache, bytes);
		count -= n;
		screen += n * active->w;
		row = 0;
	}
}
// Picasso clips glyphs through the inclusive bottom edge. Protect the first
// retained row against a second blend when repainting an exposed top strip.
static int repaint_strip(int rows) {
	if (rows < 0) {
		history.edge = -rows;
		memcpy(active->back + active->h * active->w, active->back - rows * active->w,
		        active->w * sizeof(*active->back));
	}
	return rows;
}
void ag_restore_edge(void) {
	if (history.edge) {
		memcpy(active->back + history.edge * active->w, active->back + active->h * active->w,
		        active->w * sizeof(*active->back));
		history.edge = 0;
	}
}
static int scroll_rows;
int ag_scroll_rows(int w, int h) {
	int dy = scroll_rows;
	scroll_rows = 0;
	if (!dy)
		return 0;
	int n = abs(dy);
	if (w != active->w || h != active->h || n > HISTORY_ROWS || n >= h) {
		history.above = history.below = 0;
		return 0;
	}
	if (!history.rows)
		history.rows = malloc((h + HISTORY_ROWS) * w * sizeof(uint16_t));
	uint16_t *pixels = active->back;
	int y = active->y;
	bool down = dy > 0;
	if (history.rows) {
		int start = down ? 0 : h - n;
		transfer_rows(y - dy + start, n, pixels + start * w, true);
	}
	memmove(pixels + (down ? 0 : n * w), pixels + (down ? n * w : 0),
	        (h - n) * w * sizeof(*pixels));
	if (!history.rows)
		return repaint_strip(dy);

	int *leaving = down ? &history.above : &history.below;
	int *entering = down ? &history.below : &history.above;
	*leaving = bound(*leaving + n, HISTORY_ROWS);
	int cached = bound(*entering, n);
	*entering -= cached;
	if (cached) {
		int start = down ? h - n : n - cached;
		transfer_rows(y + start, cached, pixels + start * w, false);
	}
	history.restored = cached == n;
	return down ? n - cached : repaint_strip(cached - n);
}
// Consumed by the same ScrollView paint, before painting child frames.
// The scrollbar still repaints even on a complete cache hit.
bool ag_rows_restored(void) {
	bool hit = history.restored;
	history.restored = false;
	return hit;
}
static void invert(struct page *p, int x, int y, int w, int h) {
	x -= p->x;
	y -= p->y;
	int end = bound(x + w, p->w), bottom = bound(y + h, p->h);
	for (int i = bound(y, p->h); i < bottom; i++)
		for (int j = bound(x, p->w); j < end; j++)
			p->back[i * p->w + j] ^= 0xffff;
}
static void highlight(struct page *p) {
	if (p->focus < 0)
		return;
	struct link *l = &p->links[p->focus];
	if (l->image && l->w > 4 && l->h > 4) {
		// Keep the picture in its original colours while focused.
		invert(p, l->x, l->y, l->w, 2);
		invert(p, l->x, l->y + l->h - 2, l->w, 2);
		invert(p, l->x, l->y + 2, 2, l->h - 4);
		invert(p, l->x + l->w - 2, l->y + 2, 2, l->h - 4);
		return;
	}
	if (!l->lines) {
		invert(p, l->x, l->y, l->w, l->h);
		return;
	}
	// Wrapped inline boxes may overlap (padding, mixed font heights).
	// XOR each covered pixel only once, including on deselection.
	for (int y = p->y; y < p->y + p->h; ++y) {
		int left = p->x + p->w, right = p->x;
		if (y >= l->y && y < l->y + l->h) {
			left = l->x;
			right = l->x + l->w;
		}
		for (unsigned i = 0; i < l->lines; ++i) {
			struct fragment *f = &p->fragments[l->first + i];
			if (y >= f->y && y < f->y + f->h) {
				if (left > f->x)
					left = f->x;
				if (right < f->x + f->w)
					right = f->x + f->w;
			}
		}
		if (left < right)
			invert(p, left, y, right - left, 1);
	}
}
// Include wrapped lines when revealing a link near the edge of the viewport.
static int link_bottom(struct page *p, struct link *l) {
	int bottom = l->y + l->h;
	for (unsigned i = 0; i < l->lines; i++) {
		struct fragment *f = &p->fragments[l->first + i];
		if (f->y + f->h > bottom)
			bottom = f->y + f->h;
	}
	return bottom;
}
// Follow visual order even when a main landmark reordered the link list.
static bool earlier(struct link *a, struct link *b) {
	if (a->y != b->y)
		return a->y < b->y;
	if (a->x != b->x)
		return a->x < b->x;
	return a < b;
}
static bool intersects(struct page *p, int x, int y, int w, int h) {
	return w > 0 && h > 0 && x < p->x + p->w && x + w > p->x &&
	        y < p->y + p->h && y + h > p->y;
}
static bool visible(struct page *p, struct link *l) {
	if (intersects(p, l->x, l->y, l->w, l->h))
		return true;
	for (unsigned i = 0; i < l->lines; i++) {
		struct fragment *f = &p->fragments[l->first + i];
		if (intersects(p, f->x, f->y, f->w, f->h))
			return true;
	}
	return false;
}
static void vertical(struct page *p, int dy) {
	bool down = dy > 0;
	struct link *current = p->focus >= 0 ? &p->links[p->focus] : NULL, *best = NULL;
	if (p->fit && (!current || !visible(p, current))) {
		for (int i = 0; i < p->count; i++) {
			struct link *l = &p->links[i];
			if (visible(p, l) && (!best || earlier(l, best)))
				best = l;
		}
		if (best) {
			p->focus = best - p->links;
			return;
		}
		current = NULL;
	}
	for (int i = 0; i < p->count; i++) {
		struct link *l = &p->links[i];
		if (l == current || l->w <= 0 || l->h <= 0 || l->x >= p->x + p->w || l->x + l->w <= p->x)
			continue;
		if (current && earlier(current, l) != down)
			continue;
		if (l->y + l->h <= p->y + (down ? 0 : dy) || l->y >= p->y + p->h + (down ? dy : 0))
			continue;
		if (!best || earlier(l, best) == down)
			best = l;
	}
	if (best) {
		p->focus = best - p->links;
		int bottom = link_bottom(p, best);
		if (best->y < p->y || bottom - best->y > p->h)
			p->y = best->y;
		else if (bottom > p->y + p->h)
			p->y = bottom - p->h;
	} else
		p->y += dy;
}
static void move_selection(struct page *p, enum command cmd, int dx, int dy) {
	if (cmd == STEP)
		vertical(p, dy);
	else if (cmd == FOCUS && p->count) {
		p->focus =
		        p->focus < 0 ? (dx < 0 ? p->count - 1 : 0) : (p->focus + p->count + dx) % p->count;
		struct link *l = &p->links[p->focus];
		p->x = l->x - 8;
		int bottom = link_bottom(p, l);
		if (l->y < p->y || bottom > p->y + p->h) {
			p->y = l->y - p->h / 3;
			if (bottom > p->y + p->h)
				p->y = bottom - l->y > p->h ? l->y : bottom - p->h;
		}
	} else if (cmd == MOVE) {
		if (!p->fit || abs(dy) != p->h)
			p->focus = -1;
		p->x += dx;
		p->y += dy;
	}
}

// The worker is idle at submission. A visible selection needs only the
// old and new highlight rows, without entering WebCore or changing layout.
bool focus_visible(struct page *p, enum command cmd, int dx, int dy, int *top, int *bottom) {
	if (!p->fit || !p->count || (cmd != FOCUS && cmd != STEP))
		return false;
	int old = p->focus, y = p->y;
	move_selection(p, cmd, dx, dy);
	int next = p->focus;
	p->focus = old;
	p->x = 0;
	if (p->y != y || next < 0) {
		p->y = y;
		return false;
	}
	*top = p->h;
	*bottom = 0;
	for (int i = 0; i < 2; i++) {
		if (i)
			p->focus = next;
		if (p->focus < 0)
			continue;
		struct link *l = &p->links[p->focus];
		int start = bound(l->y - y, p->h), end = bound(link_bottom(p, l) - y, p->h);
		if (start < *top)
			*top = start;
		if (end > *bottom)
			*bottom = end;
		highlight(p);
	}
	return true;
}

static void paint(struct page *p) {
	scroll_rows = 0;
	int old_x = p->x, old_y = p->y;
	bool navigation = p->cmd == MOVE || p->cmd == STEP || p->cmd == FOCUS;
	if (!navigation)
		history.above = history.below = 0;
	MC_RECT r = {0, 0, p->w, p->h};
	MC_SIZE size = {0};
	macross_view_get_contents_size(view, &size);
	if (p->fit && size.w > p->w) {
		reader(p, "Text: wide page");
		return;
	}
	// Undo the old XOR before moving the backing pixels.
	if (navigation)
		highlight(p);
	move_selection(p, p->cmd, p->dx, p->dy);
	p->x = p->fit ? 0 : bound(p->x, size.w - p->w + 8);
	p->y = bound(p->y, size.h - p->h + 8);
	if (!navigation || old_x != p->x || old_y != p->y) {
		macross_view_set_position(view, p->x, p->y);
		macross_view_get_position(view, &p->x, &p->y);
#ifndef AGAVE_FULL_PAINT
		if (navigation && p->fit && p->x == old_x)
			scroll_rows = p->y - old_y;
#endif
		if (!navigation || old_x != p->x || old_y != p->y)
			macross_view_update(view, &r);
		if (scroll_rows)
			history.above = history.below = 0;
		scroll_rows = 0;
	}
	if (p->cmd == STEP && p->focus >= 0) {
		struct link *l = &p->links[p->focus];
		if (!visible(p, l))
			p->focus = -1;
	}
	if ((p->cmd == OPEN || p->cmd == RENDER || p->cmd == CLEAR) && p->fit) {
		// Exclude the scrollbar and page border from the blank-screen check.
		bool blank = true;
		for (int y = 2; blank && y < p->h - 8; y++)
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
	highlight(p);
	if (p->cmd != TICK && !navigation)
		printf("agave: paint %dx%d viewport=%dx%d xy=%d,%d links=%d fit=%d js=%d peak=%u\n", size.w,
		        size.h, p->w, p->h, p->x, p->y, p->count, p->fit, p->script,
		        (unsigned)engine_peak());
	status(p, "%s", p->focus >= 0 ? p->links[p->focus].label : p->title);
}
static void handle(struct page *p) {
	library_load(&p->library);
	if (p->cmd == CLEAR_COOKIES) {
		bool ok = sites_clear_cookies();
		status(p, "%s", ok ? "Cookies cleared" : "Could not clear cookies");
		printf("agave: clear cookies ok=%d\n", ok);
		return;
	}
	if (p->cmd == BOOKMARK) {
		bool remove = collection_find(&p->library.marks, p->address) >= 0;
		int err = toggle_mark(&p->library, p->address);
		status(p, "%s", err ? "Bookmark failed" : remove ? "Bookmark removed" : "Bookmarked");
		printf("agave: bookmarks %u err=%d\n", p->library.marks.count, err);
		return;
	}
	if (p->cmd == CLEAR_RECENT) {
		history_trim(p, true);
		memset(p->history, 0, sizeof(p->history));
		p->depth = 0;
		int err = clear_recent(&p->library);
		status(p, "%s", err ? "Clear failed" : "History cleared");
		printf("agave: history cleared err=%d\n", err);
		return;
	}
	if (p->cmd == SAVE_PAGE) {
		save_file(p);
		return;
	}
	if (p->cmd == CLEAR || (p->site_data && p->cmd != RESIZE)) {
		history_trim(p, true);
		p->cacheable = false;
		forget_assets(&p->assets);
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
	if (p->cmd == RESIZE) {
		// The row cache is sized for the old viewport. Keep the live DOM and form values.
		reset_history();
		if (p->picture) {
			struct fetch_result image = {.body = p->html, .len = p->len};
			if (!direct_image(p, &image)) {
				memset(p->back, 0, p->w * p->h * 2);
				status(p, "Image resize failed");
			} else
				status(p, "Image: %s", p->title);
		} else if (view) {
			int focus = p->focus;
			macross_view_resize(view, (void *)p->back, p->w, p->h, p->w * 2);
			macross_view_reflow(view);
			forget_links(p);
			p->main_y = ag_links(view, p->fit ? p->h : 0);
			p->focus = focus < p->count ? focus : -1;
			paint(p);
		}
		return;
	}
	if (view && (p->cmd == ACTIVATE || p->cmd == TICK)) {
		int index = p->focus;
		int old_y = index >= 0 ? p->links[index].y : 0;
		bool received = false;
		if (p->cmd == ACTIVATE) {
			index = p->dx;
			if (index < 0 || index >= p->count || !p->links[index].kind)
				return;
			p->submitting = true;
			p->form_ready = false;
			p->form_rejected = false;
			ag_activate(index, p->dy == 1 ? p->input : NULL, p->dy == 2, p->dy - 3);
			p->submitting = false;
			memset(p->input, 0, sizeof(p->input));
		} else {
			if (p->ticks)
				p->ticks--;
			if (image_ready()) {
				received = true;
				finish_picture();
				if (p->fit)
					ag_image_links(view);
			}
			if (!received && !ag_timer_due()) {
				status(p, "%s", index >= 0 ? p->links[index].label : p->title);
				return;
			}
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
			int main_y = ag_links(view, p->fit ? p->h : 0);
			p->focus = index < p->count ? index : -1;
			if (received && p->focus >= 0 && p->y > 0)
				p->y += p->links[index].y - old_y;
			else if (received && p->main_y && main_y && p->y >= p->main_y)
				// Late header images must not push the profile back off screen.
				p->y += main_y - p->main_y;
			p->main_y = main_y;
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
			reader(p, p->interrupted ? "Partial: disconnected"
			                         : p->plain ? "Text view" : "Text: large page");
			return;
		}
		status(p, "Starting renderer");
		engine_begin();
		if (macross_initialize(PIXEL_FORMAT_RGB16, p->w, p->h))
			ag_abort();
		ag_limit();
		MC_CONFIG cfg = {0};
		macross_get_config(&cfg);
		cfg.enable_javascript = p->script;
		cfg.autoload_images = p->inline_images;
		cfg.enable_cookies = 0;
		cfg.enable_plugin = 0;
		cfg.block_popup = 1;
		cfg.scrollbar_width = 6;
		cfg.fontsize = p->w < 180 ? 11 : 14;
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
		status(p, "Parsing HTML");
		if (macross_view_load_html(view, simple ? simple : p->html,
		            !strcmp(p->address, HOME) ? "https://example.com/" : p->address))
			ag_abort();
		ag_free(simple); // WebView has copied the document into SharedBuffer.

		status(p, p->script ? "Processing scripts" : "Processing page");
		for (int i = 0; i < 24; i++) {
			if (p->cancel || p->stop)
				ag_abort();
			// Zero-delay events become due on the next system tick.
			if (!ag_timer_due())
				usleep(10000);
			macross_event_dispatch();
			if (!ag_loading(view) && !ag_timer_due())
				break;
		}
		if (p->fit && strcmp(p->address, HOME)) {
			status(p, "Fitting page width");
			macross_view_set_rendering_mode(view, MC_RENDERING_SMARTFIT, p->w - 6);
			ag_style(view, fit_css);
			ag_image_links(view);
		} else if (!p->fit && p->inline_images) {
			char css[144];
			snprintf(css, sizeof(css),
			        "img{max-height:%dpx!important;min-height:0!important;height:auto!important;"
			        "width:auto!important}",
			        p->h);
			ag_style(view, css);
		}
		status(p, "Laying out page");
		macross_view_reflow(view);
		status(p, "Finding links");
		p->y = p->main_y = ag_links(view, p->fit ? p->h : 0);
		if (p->cmd == OPEN && p->restored) {
			// Only reuse a selection on the same cached response.
			struct back_entry *last = &p->history[p->depth];
			p->x = last->x;
			p->y = last->y;
			if (last->focus >= 0 && last->focus < p->count)
				p->focus = last->focus;
		}
		status(p, "Drawing page");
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
	forget_assets(&p->assets);
	history_trim(p, true);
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
