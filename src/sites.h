// SPDX-License-Identifier: MIT
#pragma once
#include "url.h"
#include <stdint.h>
#define FORM_MAX    4096
#define COOKIE_MAX  512
#define STORAGE_MAX 4096
bool sites_load(void);
void sites_save(void);
bool sites_clear(void);
bool sites_clear_cookies(void);
void sites_session_end(void);
void sites_set(const struct url *, const char *);
void sites_header(const struct url *, char *, size_t);
const char *sites_get(const struct url *);
int sites_put(const struct url *, const char *);
