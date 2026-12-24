# Agave live browsing on FW89

24 December 2026. Test devices were the EL71 at 240 × 320 and S75 at 132 × 176 on the built-in emulator cell with debug firmware. The attached gallery contains native PNG captures of the live HTTPS responses. Agave used the phone network and TLS APIs directly. No page conversion service or saved HTML was used for the screenshots.

## Method

The standard package under development had test-only URL shortcuts on the home screen. Each test started at home. Separate emulator instances and retries were used. Fit width was on. External resources and site data were off. The JS row re-renders the same Google Search document with inline JavaScript on. All other pages had JS off. HTTP 200 on Google Search led to a redirect/help page in both modes. No search results appeared. Loading repository navigation does not establish that sign-in, code editing or other interactive features work.

The FW89 base was 846ec2302 with the GPRS change in c03cbe4ab on branch fw89-agave-sdk. The debug firmware was built before the commit, so its embedded revision shows the base. There is no SDK ABI change. To use the fix in a separate FW89 checkout based on 846ec2302, apply the included FW89-gprs.patch with git apply, then follow FW89's normal build procedure. The package alone cannot fix a firmware leak.

## RAM

Each pair below lists EL71 then S75. Values are MiB, dividing bytes by 1,048,576. FW89's heap command reports the NuttX heap for the entire system, including network and UI work. The emulator host's memory consumption and RAM reserved outside that heap are excluded. Sampling roughly every 0.85 host seconds plus command overhead can miss brief spikes. Renderer peaks are measured by Agave's allocator, including its bookkeeping, through first paint or engine teardown on fallback. They are already part of system heap usage and may occur between samples.

Baseline system heap use before launching Agave was about 1.86 / 2.01 MiB. A fresh Agave home screen used about 3.00 / 2.91 MiB. After networking, Back typically returned to 3.22 / 3.12 MiB. Some retries started with a warm network. The CSV records the individual baselines and readings in bytes. The text files list tuples of used bytes, free bytes and largest free block. The JS rerender shares the return to home with the original search.

| Page | Highest sampled heap | Free at that sample | Renderer peak |
| --- | ---: | ---: | ---: |
| Google Search | 3.67 / 3.61 | 11.30 / 11.37 | 1.38 / 1.37 |
| Google Search with JavaScript | 4.37 / 4.50 | 10.60 / 10.48 | 2.06 / 2.06 |
| Wikipedia · Siemens Mobile | 7.59 / 7.58 | 7.39 / 7.40 | 4.54 / 4.60 |
| GitHub · python/cpython | 7.66 / 7.92 | 7.31 / 7.06 | 4.51 / 4.84 |
| GitHub homepage | 5.50 / 6.89 | 9.48 / 8.09 | 4.49 / 4.49 |
| Google homepage | 4.33 / 4.23 | 10.65 / 10.75 | 1.57 / 1.55 |
| Wikipedia portal | 6.99 / 6.93 | 7.98 / 8.05 | 4.07 / 4.08 |
| Python.org | 4.80 / 4.76 | 10.17 / 10.22 | 2.04 / 2.08 |
| CNN Lite | 7.84 / 7.66 | 7.13 / 7.32 | 4.96 / 4.96 |
| Hacker News | 4.27 / 4.18 | 10.71 / 10.80 | 1.55 / 1.53 |

## Fixes and remaining limits

* Before the FW89 change, one search and Back left total heap use at 6,600,112 / 6,439,488 bytes. With the fix after the search and JS toggle the readings were 3,377,736 / 3,276,016. Inspection of an earlier accumulated heap found 11,204 live 408-byte blocks of the dominant size, including modem receive buffers. The pinned GPRS callbacks now free the buffers after dispatch. That change applies to all apps.
* The actual HTTP header buffer now matches the 12 KiB limit. Wikipedia previously stopped at 8 KiB. A single empty top-level GET can be attempted again. POST submissions are never retried. Chunk framing can finish without waiting for connection closure. Gzip output shrinks to the decoded length when possible. Large downloads check for a complete document or a full 384 KiB prefix starting at 64 KiB of wire data.
* Fit width now starts at a visible main landmark when a long menu precedes it and collects those links first. Original layout retains the page top. Wikipedia still has language and article menus. The mobile fonts lack some glyphs. Some adjacent link labels can run together.
* The multilingual Wikipedia homepage switched to the reader because of its width. GitHub's homepage hit the body cap and switched to partial text. CNN Lite, Hacker News, Python.org, the Wikipedia article and the CPython repository rendered graphically.
* Transfer reliability varied. Initial attempts included empty Google responses and timeouts on GitHub and CNN. The figures describe selected completed loads during the fixes. The test builds span the 1.1 to 1.2 changes. The repository was retested after the chunk fix and GitHub's homepage after the gzip fix. The table is not a first-attempt success rate or a full rerun on a single package hash.
* Both editions passed make check. The local emulator suite covered reflow, JS, forms, images and storage. An additional fixture dropped an initial request, sent a 9 KiB header and held a chunked connection open past the idle timeout. Both phones rendered the page. Files installed the final standard build on EL71 and static build on S75. No physical hardware was tested.

The exact installation packages both opened Hacker News over HTTPS from the home screen. See the release captures in the archive. The larger live site matrix used the standard edition.

## Test URLs

* [Google Search](https://www.google.com/search?q=Siemens+EL71&hl=en)
* [Wikipedia · Siemens Mobile](https://en.wikipedia.org/wiki/Siemens_Mobile)
* [GitHub · python/cpython](https://github.com/python/cpython)
* [Hacker News](https://news.ycombinator.com/)
* [Python.org](https://www.python.org/)
* [CNN Lite](https://lite.cnn.com/)
* [Wikipedia portal](https://www.wikipedia.org/)
* [GitHub homepage](https://github.com/)
* [Google homepage](https://www.google.com/)
