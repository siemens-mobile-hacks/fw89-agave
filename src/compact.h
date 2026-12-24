// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stddef.h>

// For display with scripts and network resources disabled only. The caller
// reserves len+1 bytes. Input and output may coincide.
size_t compact_html(char *out, const char *html, size_t len);

// Return an unfinished, oversized raw-text block at the end of a full buffer.
size_t raw_block(const char *html, size_t len, const char **closing);
size_t raw_end(const char *html, size_t len, const char *closing);
size_t main_start(const char *html, size_t len);
