// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "html.h"
#include "url.h"

int main(void) {
	struct url base, next;
	assert(!url_parse(&base, "Example.com/news/story?q=1"));
	assert(base.https && !strcmp(base.host, "example.com") && url_port(&base) == 443);
	assert(!url_join(&next, &base, "../today#heading"));
	assert(!strcmp(next.path, "/today"));
	assert(!url_join(&next, &base, "?q=2"));
	assert(!strcmp(next.path, "/news/story?q=2"));
	assert(!url_join(&next, &base, "//other.test/path") && next.https);
	assert(url_parse(&next, "ftp://example.com/"));
	assert(url_parse(&next, "http://example.com:65536/"));
	assert(url_parse(&next, "http://example.com/\r\nBad"));

	const char html[] = "<style>hidden</style><p>First &amp; second</p>"
	                    "<script>hidden</script><a href='../today'>Read</a>";
	struct html_links links;
	char *text = html_to_text(html, strlen(html), &base, &links, NULL, NULL);
	assert(text && strstr(text, "First & second") && !strstr(text, "hidden"));
	assert(links.count == 1 && !strcmp(links.link[0].url, "https://example.com/today"));
	free(text);
	return 0;
}
