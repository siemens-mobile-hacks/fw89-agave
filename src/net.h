// SPDX-License-Identifier: MIT
#pragma once
#include "browser.h"
#include "fetch.h"
int download(struct page *, struct url *, struct fetch_result *, uint32_t resource_budget_ms);
void status(struct page *, const char *, ...);
void progress(struct page *, const char *, uint32_t, uint32_t);
uint32_t page_ms(void);
