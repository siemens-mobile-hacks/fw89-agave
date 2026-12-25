// SPDX-License-Identifier: MIT
#include "downloads.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The UI owns the queue. Only the running request has a network thread.
// It owns job.file until fetch_finish joins it, including during cancellation.
static const char *const states[] = {
        "Queued", "Downloading", "Pausing", "Paused", "Cancelling", "Cancelled", "Failed", "Saved"};
static const struct fw89_screen_def detail_screen;

static void discard(struct job *job) {
	output_finish(&job->file.out, -ECANCELED);
	job->file.offset = job->file.total = 0;
	job->file.validator[0] = 0;
}
static bool terminal(struct job *j) {
	return j->state == SAVED || j->state == CANCELLED || (j->state == FAILED && !j->file.out.file);
}
bool downloads_pending(struct downloads *d) {
	for (unsigned i = 0; i < d->count; i++)
		if (!terminal(&d->jobs[i]))
			return true;
	return false;
}
static void start_next(struct downloads *d) {
	for (unsigned i = 0; !d->active && i < d->count; i++) {
		struct job *j = &d->jobs[i];
		if (j->state != QUEUED)
			continue;
		j->base = j->file.offset;
		j->started = 0;
		j->error = 0;
		d->request = fetch_start(&j->url, NULL, j->cookies, FILE_REQUEST, &j->file, 75, &j->error);
		if (!d->request) {
			j->state = FAILED;
			continue;
		}
		j->state = RUNNING;
		d->active = j;
	}
}
static void finish(struct downloads *d) {
	struct job *j = d->active;
	struct fetch_result *r = &d->result;
	int err = fetch_finish(d->request, r);
	free(r->body);
	r->body = NULL;
	d->active = NULL;
	d->request = NULL;
	if (!err && *r->saved) {
		j->state = SAVED;
		j->progress.bytes = j->progress.total = r->len;
		snprintf(j->progress.filename, sizeof(j->progress.filename), "%s",
		        strrchr(r->saved, '/') + 1);
		if (!d->detail || j != d->selected)
			fw89_toast("Download saved", FW89_ICON_FOLDER_OPEN);
		return;
	}
	j->progress.bytes = j->file.offset;
	j->progress.total = j->file.total;
	if (j->state == CANCELLING) {
		discard(j);
		j->state = CANCELLED;
	} else if (j->state == PAUSING) {
		j->state = PAUSED;
	} else if (!err && r->status >= 300 && r->status < 400 && *r->location && !r->location_long &&
	           ++j->redirects <= 5) {
		struct url next;
		if (!url_join(&next, &j->url, r->location) && (!j->url.https || next.https)) {
			discard(j);
			j->cookies[0] = 0;
			j->url = next;
			j->progress = (struct fetch_progress){0};
			j->state = QUEUED;
			return;
		}
		j->state = FAILED;
	} else if (!err && r->status == 416 && j->file.offset) {
		discard(j);
		j->state = QUEUED;
	} else {
		if (err == -EINVAL || err == -ENOSPC) {
			discard(j);
			j->progress.bytes = j->progress.total = 0;
		}
		j->state = FAILED;
		j->error = err;
		printf("agave: save failed %d status=%d\n", err, r->status);
		if (!d->detail || j != d->selected)
			fw89_toast("Download failed", FW89_ICON_WARNING);
	}
	printf("agave: download %s offset=%u\n", states[j->state], (unsigned)j->file.offset);
}
void downloads_clear_cookies(struct downloads *d) {
	d->pending_cookies[0] = 0;
	for (unsigned i = 0; i < d->count; i++)
		d->jobs[i].cookies[0] = 0;
}
void downloads_close(struct downloads *d) {
	if (d->request) {
		fetch_cancel(d->request);
		fetch_finish(d->request, &d->result);
		free(d->result.body);
	}
	for (unsigned i = 0; i < d->count; i++)
		discard(&d->jobs[i]);
}

static const char *name(struct job *j) {
	return *j->progress.filename ? j->progress.filename : j->url.host;
}
static unsigned percent(struct job *j) {
	struct fetch_progress *p = &j->progress;
	return !p->total ? 0 : p->bytes >= p->total ? 100 : (uint64_t)p->bytes * 100 / p->total;
}
static void row(fw89_screen *s, unsigned i, struct fw89_row *out) {
	struct downloads *d = fw89_screen_ctx(s);
	struct job *j = &d->jobs[i];
	out->label = name(j);
	out->flags = FW89_ROW_DATA;
	if (j->progress.total && j->state != CANCELLED) {
		snprintf(j->summary, sizeof(j->summary), "%s  %u%%", states[j->state], percent(j));
		out->usage = percent(j) * 10;
		out->sub = j->summary;
	} else
		out->sub = states[j->state];
}
static void list_build(fw89_screen *s) {
	struct downloads *d = fw89_screen_ctx(s);
	fw89_title(s, "Downloads");
	if (d->count)
		fw89_list(s, d->count, FW89_ROW_DOUBLE, row, 0);
	else
		fw89_empty(s, FW89_ICON_FOLDER_OPEN, "No downloads", "Press 1 on a page");
	fw89_softkeys(s, d->count ? "Open" : NULL, 0, "Back");
}
static void list_open(fw89_screen *s, unsigned i) {
	struct downloads *d = fw89_screen_ctx(s);
	d->selected = &d->jobs[i];
	d->detail = fw89_screen_push(d->app, &detail_screen, d);
}
static void list_destroy(fw89_screen *s) {
	struct downloads *d = fw89_screen_ctx(s);
	d->list = NULL;
}
static const struct fw89_screen_def list_screen = {
        .id = "downloads", .build = list_build, .activate = list_open, .destroy = list_destroy};
void downloads_show(struct downloads *d) {
	d->list = fw89_screen_push(d->app, &list_screen, d);
}

static void action(fw89_screen *s, int i) {
	struct downloads *d = fw89_screen_ctx(s);
	struct job *j = d->selected;
	if (i < 0 || j->state == SAVED || j->state == CANCELLED ||
	        (i == 0 && j->state != d->action_state && j->state != RUNNING))
		return;
	if (i == 1) {
		if (j == d->active) {
			j->state = CANCELLING;
			fetch_cancel(d->request);
		} else {
			discard(j);
			j->state = CANCELLED;
		}
	} else if (j->state == RUNNING) {
		j->state = PAUSING;
		fetch_cancel(d->request);
	} else if (j->state == QUEUED)
		j->state = PAUSED;
	else if (j->state == PAUSED || j->state == FAILED) {
		j->redirects = 0;
		j->state = QUEUED;
	}
	printf("agave: download %s\n", states[j->state]);
}
static bool detail_key(fw89_screen *s, const struct fw89_key *key) {
	if (key->type != FW89_KEY_PRESS ||
	        (key->role != FW89_ROLE_SOFT_LEFT && key->role != FW89_ROLE_CENTER))
		return false;
	struct downloads *d = fw89_screen_ctx(s);
	struct job *j = d->selected;
	if (j->state == SAVED || j->state == CANCELLED) {
		fw89_screen_pop(s);
		return true;
	}
	if (j->state == CANCELLING || j->state == PAUSING)
		return true;
	d->action_state = j->state;
	const char *items[] = {j->state == PAUSED   ? "Resume"
	                       : j->state == FAILED ? (j->file.offset ? "Resume" : "Retry")
	                                            : "Pause",
	        "Cancel download"};
	fw89_sheet(s, "Download", items, 2, 0, action);
	return true;
}
static void detail_destroy(fw89_screen *s) {
	struct downloads *d = fw89_screen_ctx(s);
	d->detail = NULL;
}
static void size_text(char *buf, uint32_t bytes) {
	unsigned unit = 0;
	static const char *units[] = {"B", "KiB", "MiB", "GiB"};
	uint32_t scale = 1;
	while (bytes / scale >= 1024 && unit < 3) {
		scale *= 1024;
		unit++;
	}
	unsigned n = bytes / scale;
	if (unit && n < 10)
		snprintf(buf, 16, "%u.%u %s", n, (unsigned)((uint64_t)(bytes % scale) * 10 / scale),
		        units[unit]);
	else
		snprintf(buf, 16, "%u %s", n, units[unit]);
}

static void detail_keys(struct downloads *d, fw89_screen *s) {
	d->done = d->selected->state == SAVED || d->selected->state == CANCELLED;
	fw89_softkeys(s, d->done ? "Done" : "Options", 0, d->list || d->done ? "Back" : "Hide");
}
static void update(struct downloads *d, fw89_screen *s) {
	struct job *j = d->selected;
	struct fetch_progress *p = &j->progress;
	char got[16], total[16], rate[16], amount[48], label[48], speed[24] = "", eta[48] = "";
	size_text(got, p->bytes);
	if (p->total) {
		size_text(total, p->total);
		snprintf(amount, sizeof(amount), "%s / %s", got, total);
	} else
		snprintf(amount, sizeof(amount), "%s received", got);
	uint32_t elapsed = fw89_ms() - j->started;
	bool active = j->state == RUNNING;
	if (d->done != (j->state == SAVED || j->state == CANCELLED))
		detail_keys(d, s);
	if (!active)
		snprintf(label, sizeof(label), "%s",
		        j->state == FAILED && j->error == -ENOSPC ? "Storage full" : states[j->state]);
	else if (p->total)
		snprintf(label, sizeof(label), "%u%%", percent(j));
	else if (p->bytes)
		snprintf(label, sizeof(label), "Receiving%.*s", (int)(elapsed / 400 % 4), "...");
	else {
		static const char *const stages[] = {
		        "Resolving", "Connecting", "Securing", "Requesting", "Loading"};
		strcpy(label, stages[p->state]);
	}
	if (active && j->started && elapsed >= 500 && p->bytes > j->base) {
		unsigned bps = (uint64_t)(p->bytes - j->base) * 1000 / elapsed;
		size_text(rate, bps);
		snprintf(speed, sizeof(speed), "%s/s", rate);
		if (bps && p->total > p->bytes) {
			unsigned left = 1 + (p->total - p->bytes - 1) / bps;
			if (left >= 3600)
				snprintf(eta, sizeof(eta), "%u h %u min left", left / 3600, left / 60 % 60);
			else
				snprintf(eta, sizeof(eta), "%u:%02u left", left / 60, left % 60);
		}
	}
	fw89_el_set_text(s, d->file, name(j));
	fw89_el_set_text(s, d->phase, label);
	fw89_el_set_hidden(s, d->bar.id, (!active && !p->total) || j->state == CANCELLED);
	if (active || p->total)
		meter_update(s, &d->bar, p->bytes, p->total);
	fw89_el_set_text(s, d->amount, j->state == CANCELLED ? "" : amount);
	fw89_el_set_text(s, d->rate, speed);
	fw89_el_set_text(s, d->eta, active ? eta : j->file.folder);
}
static void detail_build(fw89_screen *s) {
	struct downloads *u = fw89_screen_ctx(s);
	fw89_screen_style(s, FW89_SCREEN_NO_PAD);
	fw89_title(s, "Download");
	bool large = fw89_ui_size(FW89_SIZE_SCREEN_H) >= 300;
	fw89_panel(s, FW89_GAP_0);
	fw89_el box = fw89_el_box(s, FW89_EL_ROOT, FW89_EL_GROW | FW89_EL_FILL | FW89_EL_CENTER,
	        large ? FW89_GAP_M : FW89_GAP_XS);
	if (large)
		fw89_el_icon(s, box, 0, FW89_ICON_FOLDER_OPEN, FW89_ICONSIZE_HERO, FW89_C_ACCENT);
	u->file = fw89_el_text(
	        s, box, FW89_EL_CENTER | FW89_EL_DATA, FW89_TEXT_BODY_STRONG, FW89_C_TEXT, "Downloads");
	u->phase = fw89_el_text(s, box, FW89_EL_CENTER, large ? FW89_TEXT_TITLE : FW89_TEXT_BODY_STRONG,
	        FW89_C_ACCENT, "");
	u->amount = fw89_el_text(s, box, FW89_EL_CENTER, FW89_TEXT_CAPTION, FW89_C_TEXT, "");
	u->rate = fw89_el_text(
	        s, box, FW89_EL_CENTER | FW89_EL_DATA, FW89_TEXT_CAPTION, FW89_C_TEXT2, "");
	u->eta = fw89_el_text(
	        s, box, FW89_EL_CENTER | FW89_EL_DATA, FW89_TEXT_CAPTION, FW89_C_TEXT2, "");
	meter_build(s, &u->bar);
	detail_keys(u, s);
	update(u, s);
}
static const struct fw89_screen_def detail_screen = {
        .id = "transfer", .build = detail_build, .key = detail_key, .destroy = detail_destroy};

static bool chosen(fw89_screen *s, const char *path, void *ctx) {
	struct downloads *d = ctx;
	unsigned i = d->count;
	if (i == JOB_LIMIT) {
		for (i = 0; i < JOB_LIMIT && !terminal(&d->jobs[i]); i++)
			;
		if (i == JOB_LIMIT) {
			fw89_toast("Queue full", FW89_ICON_WARNING);
			return true;
		}
	} else
		d->count++;
	struct job *j = &d->jobs[i];
	memset(j, 0, sizeof(*j));
	j->url = d->pending;
	const char *end = j->url.path + strcspn(j->url.path, "?#");
	const char *base = end;
	while (base > j->url.path && base[-1] != '/')
		base--;
	snprintf(j->progress.filename, sizeof(j->progress.filename), "%.*s", (int)(end - base), base);
	strcpy(j->file.folder, path ? path : DOWNLOADS);
	strcpy(j->cookies, d->pending_cookies);
	d->pending_cookies[0] = 0;
	d->selected = j;
	d->show = true;
	return true;
}

void downloads_pick(struct downloads *d, const char *url, bool cookies) {
	if (url_parse(&d->pending, url)) {
		fw89_toast("Invalid address", FW89_ICON_WARNING);
		return;
	}
	// Snapshot cookies on the page thread's idle boundary, never during a page load.
	d->pending_cookies[0] = 0;
	if (cookies)
		sites_header(&d->pending, d->pending_cookies, sizeof(d->pending_cookies));
	// The editor pops itself after its callback returns.
	d->choose = true;
}
void downloads_poll(struct downloads *d) {
	if (d->choose) {
		d->choose = false;
		struct fw89_folder_pick picker = {.title = "Save to",
		        .select = "Save",
		        .reset = "Downloads",
		        .reset_sub = "Phone memory",
		        .new_folder = true,
		        .done = chosen};
		if (!fw89_folder_pick(d->app, &picker, d))
			fw89_toast("Out of memory", FW89_ICON_WARNING);
	}
	bool refresh = false;
	if (d->active) {
		struct job *j = d->active;
		struct fetch_progress p;
		fetch_get(d->request, &p);
		if (p.bytes < j->base) {
			j->base = 0;
			j->started = 0;
		}
		if (!j->started && p.bytes > j->base) {
			j->started = fw89_ms();
			printf("agave: download started total=%u\n", (unsigned)p.total);
		}
		if (!*p.filename)
			strcpy(p.filename, j->progress.filename);
		refresh = p.finished || p.total != j->progress.total || p.bytes != j->progress.bytes;
		j->progress = p;
		if (p.finished)
			finish(d);
	}
	start_next(d);
	if (d->show) {
		d->show = false;
		d->detail = fw89_screen_push(d->app, &detail_screen, d);
	}
	if (d->detail)
		update(d, d->detail);
	else if (d->list && refresh)
		fw89_list_refresh(d->list);
}
