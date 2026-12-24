# Agave 1.3 on FW89 · 50 public sites

24 December 2026 · EL71 (240 × 320) and S75 (132 × 176) emulators. The release archive includes **popular/index.html**, a self-contained gallery of native screenshots, and **popular/all-runs.csv**, the measurements for every attempt in this survey. **popular/live.csv** gives the selected result for each site and phone. Facebook login screenshots are withheld because they can contain login codes.

## Live results

| Phone | Content | Limited | Access gate or error page | Transfer failed |
| --- | ---: | ---: | ---: | ---: |
| EL71 | 18 | 15 | 11 | 6 |
| S75 | 18 | 15 | 10 | 7 |

We made 184 direct loads over emulated GPRS. Each phone visited all 50 URLs with the previous renderer and the 1.3 user agent, followed by 84 targeted retests across both phones as fixes landed. The table uses the most recent live attempt that rendered a response, including error pages. If none rendered it uses the latest failure. Earlier captures are retained when a retest times out. This measures observed first-screen compatibility across builds. Server content changed between visits and some requests timed out after receiving headers. The CSV includes failed retries.

**Content** means visible public text or useful topic links. **Limited** includes sign-in pages, navigation, prompts and empty first screens. **Gate/error** covers access challenges, rejected user agents and HTTP error responses. **Failed** means no usable body reached the renderer. The tests used the standard build with Fit width on and scripts, resources and site data off. They did not verify accounts, video playback, checkout or entire sites. The two-digit test shortcuts are absent from release packages.

## What improved

* BBC News went from reader fallback to graphical headlines on both screens. The renderer now omits scripts, large inline styles and vector markup in the default view. TechCrunch also needed less memory.
* The Guardian and IKEA put large inline blocks ahead of usable text. For gzip pages Agave can discard an oversized block while decoding and keep reading within the 384 KiB document budget. This path always uses the text reader. Key 7 switches between main and full text and key 5 opens links. See reader-controls in the gallery archive.
* A blank initial layout now triggers text extraction. The Verge shows stories. Bing exposes navigation. Title-only responses may still have no usable page body.
* A detached frame could crash WebCore when calculating its clipping rectangle. The saved NASA page reproduced the crash on both models. Both now render it graphically with 98 links. Live NASA requests returned no usable response.
* Timeouts, empty connections and disconnects have separate messages. The browser leaves the previous screen available after a failed request.

## RAM

Values in MiB, EL71 / S75. The firmware heap includes the OS, application, renderer and network buffers. Sampling with the guest heap command can miss brief peaks. The renderer separately tracks its allocator high-water mark, including allocation headers, with a 6 MiB cap. A zero means the reader ran directly. Do not add these columns together.

| Case | Highest sampled guest heap | Peak renderer |
| --- | ---: | ---: |
| All live attempts including baseline | 9.18 / 9.08 | 5.92 / 5.99 |
| Targeted live retests only | 7.68 / 7.65 | 4.47 / 4.52 |
| BBC News before | 8.56 / 8.85 | 5.76 / 5.99 |
| BBC News after | 6.08 / 6.04 | 2.97 / 3.01 |
| The Guardian | 4.07 / 3.42 | 0.00 / 0.00 |
| The Verge | 6.23 / 6.19 | 3.19 / 3.19 |
| DuckDuckGo Lite search | 3.75 / 3.63 | 1.08 / 1.03 |
| NASA saved page | 6.51 / 6.48 | 3.62 / 3.67 |

## Controlled replay

There were 96 additional runs on the release renderer using independently downloaded public HTML from 48 sites. GNU timed out and IMDb returned no body to the host. Each phone read the same saved gzip data locally. Identity responses were losslessly compressed first. This exercises decoding and rendering in isolation. It omits live DNS, TLS and GPRS, and the host sometimes received a different page. No replay is counted as a live success. Raw site bodies are excluded.

## Site-by-site live observations

| Site | EL71 | S75 |
| --- | --- | --- |
| BBC News | Content · Graphics | Content · Graphics |
| Reuters | Gate/error · HTTP 401 | Gate/error · HTTP 401 |
| AP News | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| The Guardian | Content · Reader | Content · Reader |
| New York Times | Content · Graphics | Content · Graphics |
| NPR Text | Gate/error · HTTP 403 | Failed · No usable reply |
| Al Jazeera | Failed · Timeout | Failed · Timeout |
| The Verge | Content · Reader | Content · Reader |
| Ars Technica | Limited · View controls first | Limited · View controls first |
| TechCrunch | Content · Graphics | Content · Graphics |
| Reddit | Limited · Site title only | Limited · Site title only |
| Facebook | Limited · Sign-in screen | Limited · Sign-in screen |
| Instagram | Limited · Sign-in screen | Limited · Sign-in screen |
| X | Limited · Sign-in screen | Limited · Sign-in screen |
| LinkedIn | Limited · Sign-in screen | Limited · Sign-in screen |
| TikTok | Limited · Site title only | Limited · Site title only |
| YouTube | Failed · No usable reply | Failed · No usable reply |
| Twitch | Failed · Timeout | Failed · Timeout |
| IMDb | Gate/error · HTTP 202 | Gate/error · HTTP 202 |
| Netflix | Limited · Landing page only | Limited · Landing page only |
| Amazon | Limited · Continue prompt | Limited · Continue prompt |
| eBay | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| Etsy | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| Walmart | Content · Graphics | Failed · Timeout |
| Apple | Content · Graphics | Content · Graphics |
| Microsoft | Gate/error · User agent rejected | Gate/error · User agent rejected |
| Samsung | Content · Graphics | Content · Graphics |
| GSMArena | Limited · Site navigation | Limited · Site navigation |
| Steam | Limited · Blank first view | Limited · Blank first view |
| IKEA | Content · Reader | Content · Reader |
| Bing | Limited · Navigation only | Limited · Navigation only |
| DuckDuckGo Lite | Content · Graphics | Content · Graphics |
| Yahoo | Content · Graphics | Content · Graphics |
| OpenStreetMap | Limited · Search UI, no map verified | Limited · Search UI, no map verified |
| Tripadvisor | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| Booking.com | Gate/error · HTTP 202 | Gate/error · HTTP 202 |
| Weather.com | Content · Graphics | Content · Graphics |
| ESPN | Limited · Skip links and menu | Limited · Skip links and menu |
| Britannica | Failed · No usable reply | Content · Graphics |
| Internet Archive | Limited · Requires JavaScript | Limited · Requires JavaScript |
| Stack Overflow | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| MDN | Content · Graphics | Content · Graphics |
| W3Schools | Content · Reader | Content · Reader |
| GNU | Failed · Timeout | Failed · Timeout |
| Kernel.org | Content · Graphics | Content · Graphics |
| Debian | Content · Graphics | Content · Graphics |
| Raspberry Pi | Gate/error · HTTP 403 | Gate/error · HTTP 403 |
| NASA | Failed · No usable reply | Failed · No usable reply |
| Mozilla | Content · Graphics | Content · Graphics |
| Cloudflare | Content · Graphics | Content · Graphics |
