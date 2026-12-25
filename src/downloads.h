// SPDX-License-Identifier: MIT
#pragma once
#include <fw89/fw89.h>
#include "fetch.h"
#include "meter.h"

#define JOB_LIMIT 6
enum job_state {
	QUEUED,
	RUNNING,
	PAUSING,
	PAUSED,
	CANCELLING,
	CANCELLED,
	FAILED,
	SAVED
};
struct job {
	enum job_state state;
	struct url url;
	char cookies[1024], summary[64];
	struct file_request file;
	struct fetch_progress progress;
	unsigned redirects, base;
	uint32_t started;
	int error;
};
struct downloads {
	fw89_app *app;
	fw89_screen *list, *detail;
	struct job jobs[JOB_LIMIT], *active, *selected;
	unsigned count;
	struct url pending;
	bool choose, show, done;
	char pending_cookies[1024];
	enum job_state action_state;
	fetch *request;
	struct fetch_result result;
	fw89_el file, phase, amount, rate, eta;
	struct meter bar;
};
void downloads_pick(struct downloads *, const char *, bool);
void downloads_show(struct downloads *);
void downloads_poll(struct downloads *);
void downloads_clear_cookies(struct downloads *);
void downloads_close(struct downloads *);
bool downloads_pending(struct downloads *);
