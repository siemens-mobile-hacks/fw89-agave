// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "html.h"
#include "chunks.h"
#include "url.h"

int main(void) {
	char wire[] = "5;id=x\r\n0\r\n\r\n\r\n2\r\nok\r\n0\r\n\r\n";
	bool complete;
	size_t cursor = 0;
	for (size_t n = 1; n <= strlen(wire); n++) {
		bool reference;
		dechunk(wire, n, &reference);
		probe_chunks(wire, n, &complete, &cursor);
		assert(complete == reference && cursor <= n);
	}
	assert(cursor > 0);
	for (size_t n = 0; n < sizeof(wire) - 3; n++) {
		dechunk(wire, n, &complete);
		assert(!complete);
	}
	assert(dechunk(wire, strlen(wire), &complete) == 7 && complete);
	assert(dechunk(wire, strlen(wire), NULL) == 7 && !memcmp(wire, "0\r\n\r\nok", 7));
	struct url base, next;
	assert(!url_parse(&base, "Example.com/news/story?q=1"));
	assert(base.https && !strcmp(base.host, "example.com") && url_port(&base) == 443);
	assert(!url_join(&next, &base, "../today#heading"));
	assert(!strcmp(next.path, "/today"));
	assert(!url_join(&next, &base, "?q=2"));
	assert(!strcmp(next.path, "/news/story?q=2"));
	assert(!url_join(&next, &base, "//other.test/path") && next.https);
	assert(url_parse(&next, "ftp://example.com/"));
	assert(url_join(&next, &base, "javascript:void(0)"));
	assert(!url_join(&next, &base, "?t=12:45"));
	assert(url_parse(&next, "http://example.com:65536/"));
	assert(url_parse(&next, "http://example.com/\r\nBad"));

	const char html[] = "<style>hidden</style><p>First &amp; second</p>"
	                    "<script>hidden</script><a href='../today'>Read</a>";
	struct html_links links;
	char *text = html_to_text(html, strlen(html), &base, &links, NULL, NULL);
	assert(text && strstr(text, "First & second") && !strstr(text, "hidden"));
	assert(links.count == 1 && !strcmp(links.link[0].url, "https://example.com/today"));
	free(text);
	const char edge[] =
	        "<script></scripture>hidden</script><template>hidden</template><img alt='A &amp; B'><";
	text = html_to_text(edge, strlen(edge), &base, &links, NULL, NULL);
	assert(text && !strstr(text, "hidden") && strstr(text, "[A & B]"));
	free(text);
	const char gallery[] = "<script><img src='bad'></script><!--<img src='bad'>-->"
	                       "<img src = 'a.png?x=1&amp;y=2'><img data-src='/b.jpg'><img "
	                       "src='data:image/png,not-a-url'>";
	html_images(gallery, strlen(gallery), &base, &links);
	assert(links.count == 2 &&
	        !strcmp(links.link[0].url, "https://example.com/news/a.png?x=1&y=2") &&
	        !strcmp(links.link[1].url, "https://example.com/b.jpg"));
	return 0;
}
