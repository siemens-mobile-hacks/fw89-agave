// SPDX-License-Identifier: MIT
#pragma once
#include "browser.h"
#include "fetch.h"
int download(struct page *, struct url *, struct fetch_result *, bool);
void status(struct page *, const char *, ...);
uint32_t page_ms(void);
