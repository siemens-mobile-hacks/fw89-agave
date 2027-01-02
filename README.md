# fw89-agave

Build from the repository root with `python3 ../FW89/tools/sdk/fw89pkg.py build .`
after building FW89. The SDK reads the version, listing and screenshot paths from
`fw89.json`, runs the local Makefile to build the compact module and validates
`agave.pkg89`. The engine sources are bundled. The port uses zlib from the FW89
source tree. No downloads or local credentials are needed.

Agave as an installable FW89 keypad browser. It connects directly over HTTP or HTTPS. Rendering, text extraction, image decoding and optional JavaScript all run on the phone.

**agave.pkg89** installs Agave Browser 1.17 with QuickJS. **Requires FW89 with SDK 0.105 or later.** Older firmware cannot load this package.

In Files, open the package and select **Install**, then confirm. Open Agave Browser from Apps. The separate **Run without installing** option keeps a copy in RAM until restart. If installing after a temporary run reports insufficient memory, restart and choose Install directly.

## Controls

| Key | Action |
| --- | --- |
| 0 | Edit the address. A new address starts with `https://` so the first typed letter is lowercase. |
| 1 | Open Download link with the focused link highlighted. |
| Up / Down | In the text reader, scroll three lines. In graphics mode, select nearby links and form controls in visual order. In Fit width, either key selects the first visible link if the selection is off screen. Scroll by 36 pixels through gaps. |
| Left / Right | In the text reader, move one screen up / down. In Fit width graphics, scroll one full screen without changing selection. In Original layout graphics, pan horizontally. |
| 2 / 8 | Previous / next screen. The text reader keeps one line visible between screens. |
| 3 | Submit the form containing the focused field. |
| 4 / 6 | Previous / next link or form control in graphics mode. |
| Center | Open the selected item, edit a field, open a dropdown list or press a button. With no selection, show the link list. |
| 5 | Show the link list, including in the text reader. |
| 7 | Toggle full text. From automatic reader mode this reveals the header and earlier links. |
| 9 | Toggle JavaScript, also available in Settings. |
| Left softkey | Options. Press 2 for Fullscreen, or press Up three times for Settings, twice for Downloads or once for Exit. |
| Right softkey | Stop, Back or Exit. Back uses the previous page from RAM when available. |

**Options → Fullscreen** hides the status bar, title and softkeys for this session. The softkeys still work. Press the left softkey and **2** again to exit fullscreen. The page resizes without reloading. Options hides unavailable actions and empty bookmark, history and image lists. Press **5** for links.

**Options → Settings** groups JavaScript, JS requests, page images, stylesheets, site data and privacy controls. **Clear all cookies** asks for confirmation, then removes session and saved cookies for every site, including copies held for queued downloads. It keeps local storage, bookmarks, history and your site data preference. Sites can set new cookies if you leave site data enabled.

Fit width is on by default. Choose **Options → Original layout** or **Options → Fit width** to switch. If the main landmark starts a screen or more below the top, Agave scrolls to it and lists its links first. Scroll up to reach the header. It stacks table cells, wraps long strings, removes fixed widths and disables sideways navigation. If the result still exceeds the panel width, Agave uses the text reader. Original layout restores the site's dimensions. Both modes cap CSS font sizes before layout at 16 px on EL71 and 13 px on S75. In Fit width, an image-only link with an unavailable bitmap shows its alt text or [Image]. The highlight follows each wrapped line. Changing rendering options rebuilds the document and can rerun enabled scripts.

Page text uses FW89's built-in caption and body fonts, regular and strong. Agave uses the same glyph advances for wrapping and painting. It no longer embeds a TTF or links FreeType. CSS font sizes map to these two sizes. There are no custom faces, italic outlines or optional font packs in graphical mode. Characters outside the system face use a replacement glyph or question mark. Picasso still paints the rest of the page. When images above the main section load late, Agave keeps the main content or the focused link in view.

With Fit width, scripts off and JS requests off, Agave removes inline scripts, templates, SVG and large inline stylesheets from the rendering copy of pages of at least 8 KiB. In Fit width, a blank initial viewport triggers text mode even with JavaScript on. Pages that depend on JavaScript modules may show only a title and a fallback message. Automatic text starts at the main landmark where available. The reader shows how far you’ve read as a percentage of the text in the title bar. Press 7 to see the full retained text and again to restore the automatic choice. A title alone may be all the site supplies.

**JavaScript starts on** each time you launch Agave. Choose **Settings → Disable JavaScript** or press **9** to turn it off for the session. Choose **Settings → Enable JavaScript** or press **9** again to restore it. External scripts and requests made by scripts require **Allow JS requests**. Site data starts off.

**Page images and same-origin stylesheets start on.** Settings has separate **Hide page images** and **Block stylesheets** switches. Up to six images load one at a time in the background. A small box with three dots marks each pending image. Slow transfers can continue while data arrives. Agave retries an interrupted image once. They may come from other hosts and are fetched without cookies. HTTPS pages cannot load images over HTTP. Agave recognizes ordinary img sources and falls back to data-src or the first srcset or data-srcset candidate. It displays the first frame of supported bitmaps. Images fit the available page height and preserve their proportions. Focusing an image link inverts only a two-pixel border.

Changing layout or JavaScript settings can reuse up to 256 KiB of downloaded images and styles from the current document when site data is off. Reloading or clearing site data drops these copies. The same budget now includes decoded pixels, which Agave discards first when new files need space. Before first paint, Agave dispatches events until parsing finishes, the request queue is empty and no timer is due, with a limit of 24 passes. Idle timer checks skip reflow when there is no timer due and no image ready.

### Loading and recovery

The strip above the softkeys shows the current step from host lookup and TLS through receiving the page, processing scripts and laying out the document. When the size is known, the percentage describes the current transfer or image decode. Otherwise the bar moves back and forth, with a byte count when data arrives. The full screen returns to the page when loading finishes.

For HTTPS pages and inline resources, Agave requests HTTP keep-alive and closes its socket when it reaches the declared length or final chunk. It opens a fresh connection for each request. For a top-level HTML GET interrupted after the body starts, Agave retries once on a new connection. A successful retry replaces the whole document. The two responses may differ, so Agave never joins them. After a 200 page body starts, the idle limit is 20 seconds. Incoming TLS bytes count even within an unfinished record. A second interruption can leave a usable prefix. Agave displays that text and links under **Partial: disconnected**, with no scripts or graphic rendering. It rejects invalid gzip checksums. Partial text recovery excludes POSTs, background resources and file transfers.

If a page request fails, Agave keeps a scrollable error screen open with the reason, last step and requested address. Choose **Options → Edit address** or press **0** to correct the attempted address. The editor keeps the whole URL. **Back** restores the previous view without fetching it again. **Options → Retry** or **Center** repeats the request. After a failed POST, Agave leaves Retry unavailable to avoid duplicating a submission. **Stop** cancels loading without showing a connection error. If an HTTP error includes a readable page, Agave displays the server's page and includes its HTTP code in the title.

### Files and images

The left softkey opens Options. The default destination for downloads and saved pages is **Files → Phone → Downloads** (`/data/Downloads`). Agave chooses a name from the final URL and adds a number when the file already exists. It never launches a downloaded program.

* Press **1** or choose **Options → Download link** to list the current page’s links. The list starts on the focused link, or at the first link when none is selected. Choose one to open **Save to**. **Download URL** opens an address editor. Opening a normal link to an attachment or unsupported binary response also offers Save. Confirming this prompt opens the same picker. Each download makes a fresh GET.
* **Save HTML** writes the retained HTML before reflow, independent of changes made by scripts. The file contains no bundled images, stylesheets or scripts from other requests. **Save partial HTML** warns that a page hit the limit or that the decoder skipped inline data. Use **Download URL** to try a full source transfer. Plain text pages have **Save text**.
* **Images** lists up to 32 HTTP(S) image references in the downloaded markup. Choose one to fetch it explicitly and preview its first frame at screen size. **Save image** stores the original file bytes, including the other frames, without rescaling. Direct HTTP(S) image URLs also open in the viewer. Back returns to the previous page. Choose **Show page images** to restore inline images if you disabled them.
* The **Download** screen shows the destination filename, received size and average speed. If the server reports the size, Agave shows a progress bar, percentage and estimated time remaining. For unknown sizes, an animated bar above the softkeys shows activity. Press **Hide** to browse while the transfer continues.
* In **Save to**, press Centre for the default **Downloads** folder, or open the phone or a mounted card, enter or create a folder and press **Save**. The destination applies to this transfer. Saving an already open page or image still uses the default folder.
* **Options → Downloads** shows up to six transfers. Press Up twice from Edit address to reach it. Open a row and press **Options** to pause, resume, retry or cancel. Only one file transfers at a time alongside browsing. Pausing a file frees the download slot for another queued file. Once the list fills, new transfers reuse finished entries without removing saved files.
* Resume sends a byte range from the last successful write and includes an If-Range validator when a strong ETag or Last-Modified is available. Agave checks the returned range and total before appending. Without a validator it cannot detect a same-size change on the server. A full response restarts from zero. A rejected range (416) retries as a full request. Servers that insist on gzip also restart from zero. Cancellation discards the temporary file. The queue and partial transfers live only while Agave is running. Closing Agave discards unfinished work.
* When site data is enabled, a download uses the cookies for its initial URL at selection time. Agave drops that snapshot on redirects and when you block or clear site data. File transfers do not update the page cookie store.
* Downloads request identity encoding and stream through a bounded receive buffer to a temporary file. Agave commits the completed file after checking the transfer framing. Free phone storage and the filesystem limit file size. A download or a saved page stops with **Storage full** while 512 KiB of the phone's memory, or 64 KiB of the card, are still free. Responses that insist on gzip use the bounded page decoder. Truncated or shortened downloads are rejected. Image preview also uses the 384 KiB page limit. Choose **Download link** for larger pictures.

### Bookmarks and history

**Add bookmark** saves the current address. **Bookmarks** opens the list. Open a saved page and select **Remove bookmark** to remove it. There is room for 24 bookmarks. **History** keeps the last 24 distinct successful GET addresses, newest first. The lists survive closing and reopening the browser. **Settings → Clear history** also resets Back and leaves bookmarks and site data alone.

Back keeps up to eight previous addresses. With site data off, Agave uses up to 512 KiB of RAM for complete GET responses and their downloaded images and styles. It drops decoded pixels when leaving a page. Back rebuilds the document and restores its graphical scroll position and selection where possible. Enabled scripts can run again. The oldest cached responses are released first when memory runs low. Evicted pages, POST results, incomplete responses and pages marked no-store or no-cache require a fresh GET. Reload always requests a fresh copy.

The lists are local, unencrypted files in Agave's folder: `/card/fw89var/apps/agave` with a memory card in the phone, else `/data/fw89var/apps/agave`. Addresses can include query strings. They are separate from optional site data. POST bodies, failed requests, home and file transfers are excluded from the history list.

### Interactive pages

In-page rich-text editing, design mode and formatting commands are disabled. Text inputs, text areas and password fields use the firmware editor.

Use 4 and 6 to focus fields and Center to edit. Text fields and text areas support T9 when the matching firmware dictionary is installed. Hold # to choose an input mode. Password fields use the firmware secret editor. Dropdowns open a scrollable list with the current option marked. Choose with Center or cancel with Back. Disabled choices are skipped. A change handler can open a same-origin URL by assigning document.location. Press 3 on a field or activate a submit button. Agave uses the DOM form encoder, including hidden fields. Same-origin GET and URL-encoded POST are supported. Form bodies have a 4 KiB limit. Multipart uploads and cross-origin submissions are blocked. Back and Reload use GET and never replay a POST.

**Allow JS requests** permits scripts to make same-origin GET requests using a limited fetch API with status, ok, text() and json(). Stylesheets, external scripts and these requests share a six-request allowance and a 30-second aggregate wait budget. Images use their own queue. The network work runs on the page worker and can delay scripts. JavaScript timers receive up to 30 idle dispatches at roughly one-second intervals after loading. They pause when the app leaves the foreground. There is no continuously running background service.

**Allow site data** opts into cookies and JavaScript localStorage methods. Enable it before loading a site to accept cookies from its response. Settings reset at launch. After reopening the browser, enable site data again to use stored values. **Settings → Clear site data** removes the saved values for every origin and disables saving. The firmware stores this data unencrypted in the shared app directory. Avoid sensitive accounts.

* Cookies are scoped to the exact protocol, host and port, including path and Secure checks. The store supports 16 session and 16 Max-Age cookies. Domain cookies are rejected. Expires-only cookies last for the session. The port does not expose document.cookie.
* localStorage supports key, length, getItem, setItem, removeItem and clear. There is room for four origins with up to 4 KiB of JSON per origin. Site data is allocated only when used. Changes are saved using the firmware's atomic replacement API.

## Performance in 1.10

The table shows median time in milliseconds from command submission through the FW89 UI update. Both versions ran the same local HTML, links and PNG on each emulator. These measurements exclude network time, key scanning and display scanout. The clock advances in 10 ms steps. The results describe this fixture and these emulators. Physical phone timings may differ.

| Action | Samples per device and version | EL71 1.9 | EL71 1.10 | S75 1.9 | S75 1.10 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Select another visible link with 4 or 6 | 11 | 40 | <10 | 40 | <10 |
| Scroll down into new content | 8 | 60 | 40 | 60 | 45 |
| Scroll back up | 8 | 60 | 20 | 60 | 20 |
| Revisit a screen with 8 or 2 | 6 | 125 | 20 | 75 | 20 |
| Reflow by toggling JavaScript with 9 | 4 | 610 | 450 | 520 | 375 |

When the worker is idle, Fit width can update the title and affected highlight rows directly. For vertical scrolling it caches up to 288 recently visited rows. Layout changes invalidate the saved rows. Reversing direction can reuse pixels even when only part of the strip is cached. A full hit skips WebCore painting but updates the scrollbar. The timed runs agreed on every focus index and scroll offset.

The renderer now groups small allocations into 8 KiB blocks within its 6 MiB budget. It allocates image frames at the decoded size. The tracked peak during a repeat reflow with JavaScript enabled fell from 843,095 to 699,662 bytes on EL71 and from 754,843 to 695,286 on S75. These figures exclude the asset cache and the separate scrolling buffer. That buffer uses a ring of one viewport plus 288 rows, allocated on first eligible scroll. It costs 256,320 bytes on EL71 and 109,824 on S75 with the bars visible. In fullscreen it costs 291,840 and 122,496 bytes respectively. If allocation fails, scrolling repaints newly exposed rows without the cache. The backing surface also reserves one scratch row (480 or 264 bytes) to keep antialiased text at the strip boundary from being drawn twice.

For network loads the page worker wakes on request completion. The HTTP parser resumes header and chunk scans at the last checked boundary.

## Live site tests

In 1.11, native/ contains live HTTPS results for github.com/perk11 over emulated GPRS, plus a separate HTTP replay using the FW89 Bluetooth PAN peer with cellular service off. Both use the normal browser with a test home link. For PAN the peer stops at 21,504 compressed bytes. On retry it either finishes the response or stalls again. The captures use the heading fw89.test for the replay. The source bundle omits the downloaded response and private flash images. These tests exercise recovery. They cannot establish the cause of a physical phone's disconnect.

With `Connection: close` on live HTTPS, EL71 stalled at 21,774 bytes and the retry also stalled. The text reader showed 110,299 decoded bytes. After switching to keep-alive, both live requests completed on the first attempt. The following are single runs with JavaScript enabled. RAM is the renderer's tracked peak at first paint, excluding network buffers, surfaces, stacks and the cache.

| Board | Decoded HTML bytes | Links | Renderer peak in bytes |
| --- | ---: | ---: | ---: |
| EL71 | 172,611 | 123 | 2,782,793 |
| S75 | 172,613 | 123 | 3,151,369 |

On both devices the Bluetooth replay decoded 172,597 bytes after a single interruption. With the second interruption it opened 108,263 bytes in the text reader.

To compare the native font scroll cache with full repaints, run `python3 fw89-agave/test/compare_perf.py native ref11 fast11 ref11` in the extracted bundle. The 1.11 scrolling fixture has extra paragraphs to keep the last page jump within the document on both screens.

The archive also includes the 1.10 timing logs, reference repaints and screenshots in performance/, the 1.9 page images and reflow tests in inline/, loading and error captures in loading/, the 1.8 scrolling tests and screenshots in scroll/, the 1.7 background download screenshots and test logs in downloads/, the 1.6 progress captures in progress/, the 1.5 controls verification in controls/, plus the feature gallery in features/index.html and the 1.4 test results in features/RESULTS.md. See [50-site survey](POPULAR.md) for 1.3 measurements and [earlier live tests](LIVE.md) for the 1.2 results. Open popular/index.html in the bundle to compare native screenshots.

## Build

Use FW89 branch `fw89-agave-sdk` at `933e8976180c1d1b40b4a2a74e4acaaa94c14e2c`. Alternatively, start at main `d81a7264817470e04099bbc99b198f6b27d1f29c` and run `git apply /path/to/FW89-glyph.patch` in FW89. The GPRS fix is already upstream. Build the firmware and SDK together for the target board.

Agave Browser 1.17 was built and tested with SDK 0.76, Linux, GNU Make, Bash, Python 3.12+, CMake, Ninja, curl, GNU binutils, arm-none-eabi GCC/G++ 14.2.1 and newlib. Host checks also use the zlib development headers and library. Start in the FW89 checkout with its documented environment and your own board inputs configured.

```sh
.venv/bin/python tools/fw89.py build --board el71 --board s75 --debug -j8
export FW="$PWD"
cd ../fw89-agave
make -j8 FW89="$FW" check
```

The default SDK is `$FW/build/sgold2-240x320-debug/sdk`. Set SDK to another generated SDK path if needed. The first build checks and unpacks the bundled source in `vendor/agave.tar.gz`. To use the original full upstream archive instead, export AGAVE_ARCHIVE to its absolute filename. Move the build directory aside before changing the SDK or toolchain. Make check compares both ELF files at every relocation and runs native URL, text reader, cookie isolation and storage persistence tests.

The release bundle includes the upstream source subset used by the browser. To use this copy or relink a modified library, export AGAVE_SOURCE to the absolute path of the extracted agave-d118... directory before a fresh build. This explicit local override bypasses the archive digest check. See THIRD_PARTY.md.

## Emulator

With FW still exported, the following commands create a local test flash, boot it and launch Agave Browser from Apps. They expect FW89's default app set, menu layout and emulator setup. The script reuses the named agave-el71 or agave-s75 emulator. Keep flash images private.

```sh
bash test/boot.sh el71
bash test/boot.sh s75
```

To exercise installation through the actual Files menu, start with the named emulator stopped and run `bash test/install.sh el71` or `bash test/install.sh s75`. This copies the package into the data partition, boots the emulator, selects Install and opens the installed ELF. Stop the instance after testing.

For the 50-site suite, run the following in the same environment. Replace el71 with s75 to repeat. The two-digit shortcuts only exist in the test packages. See test/popular.txt for the numbered URLs. Use a new output directory for each run.

```sh
make -j8 FW89="$FW" build/popular.pkg89
PACKAGE="$PWD/build/popular.pkg89" bash test/boot.sh el71
python3 test/popular.py el71 tmp/survey-new $(seq -w 1 50)
```

To isolate layout from the network, build the target build/offline.pkg89. For each case, place three ASCII digits for the HTTP status followed immediately by a gzip stream of the HTML in a file such as 48.gz. Include the files in the emulator data directory with the firmware flash options --no-samples --data-dir. Launch the offline build and pass the available IDs to test/popular.py. It uses the same document decoder and disables network access for page loads. The archive excludes the captured site bodies.

For public site tests, build Agave with test-only home screen shortcuts. The test loads the URLs in `test/live.h` directly. Use the same commands with s75. Use one digit for a single site. Set SCROLL=22 for extra article captures. The Google Search test also disables JavaScript on the same response. A redirect or challenge can produce HTTP 200, so inspect the pictures.

```sh
make -j8 FW89="$FW" build/live.pkg89
PACKAGE="$PWD/build/live.pkg89" bash test/boot.sh el71
python3 test/live.py el71 tmp/live 123456789
```

For image and stylesheet tests start `AGAVE_INLINE=1 python3 test/sites.py`. Boot the fixture below and run `python3 test/inline.py el71 inline` or substitute `s75`. One image is on port 8893. The other uses srcset. Expect two requests for mark.png and one for colors.css per board. Changing settings should not repeat them. Check for a green heading with both orange and teal swatches, followed by captures with images hidden, restored and stylesheets off.

With a fresh fixture boot and port 8891 free, run `python3 test/back.py el71 back` or substitute `s75`. This test serves a truncated PNG, verifies one retry and checks that Back restores the page and image without any new request.

For form tests boot the fixture with port 8891 free, wait for registration and run `python3 test/forms.py el71 forms` or substitute `s75`. This checks dropdowns, cancellation, GET and POST values, a checkbox, hidden and password fields, a textarea, a change handler and Exit.

For loading tests start `AGAVE_LOADING=1 python3 test/sites.py` and run `python3 test/loading.py el71 load` or substitute `s75` after booting the fixture below. The local server delays headers, sends fixed and chunked pages, then closes a connection without a reply. Check the screenshots for the persistent error, Retry, Back, and the two download sizes.

For the 1.10 benchmark, start `AGAVE_PERF=1 python3 test/sites.py`, boot the fixture below and run `python3 test/perf.py el71 final` or substitute `s75`. The before20 and final22 logs in performance/ cover the sequence through return2. Exclude the initial home link from the timings. The extended test continues through wrap8 to exercise cache wraparound and partial hits.

Build `build/reference.pkg89` for the same fixture with full repaints on scroll. Run the benchmark again using a distinct name for the reference. Save stdout from each run as `tmp/<name>-<board>`. To check the bundled logs and page screenshots with Python and Pillow, run `python3 fw89-agave/test/compare_perf.py performance before20 final22 ref22` from the extracted bundle. The comparison excludes the system clock, title and soft keys.

For the scrolling suite start `AGAVE_SCROLL=1 python3 test/sites.py`, use the fixture package and boot commands below and run `python3 test/scroll.py el71 final` or substitute `s75`. The test page requests 96 px text and includes closely spaced links followed by a long gap. The test checks selection, scrolling in both directions and a linked picture with images on and off.

The timed fixture measures from queuing a navigation command through updating the FW89 UI. The interval excludes physical key scanning and final display scanout. The before and final logs in scroll/ record eight Down presses and eight Up presses starting on the third link. Use the first 16 Up/Down entries for the comparison. The remaining entries test selection and image links. For the real-page regression, the emulators replayed a captured copy of [perk11.info](https://perk11.info/) with external resources off. Pressing 6 three times should select the Aquaris screenshot description below the project text. The 1.9 tests also replayed the page with its two JPEGs, selected the third link, and checked that the selection outline left the image interior unchanged.

For the queue suite start `AGAVE_QUEUE=1 python3 test/sites.py` and use the fixture and boot commands below with fresh emulator storage. Run `AGAVE_QUEUE=1 python3 test/files.py el71` or substitute `s75`. The suite selects phone memory, checks resume and restart, cancels a transfer, queues another file and loads a page while downloading. It verifies the bytes saved to both destinations by CRC.

For the download screen suite, use the same fixture and boot commands below with a fresh data partition. Start the server with `AGAVE_PROGRESS=1 python3 test/sites.py` and run `AGAVE_PROGRESS=1 python3 test/files.py el71` or substitute `s75`. The test cancels the first transfer, retries it and checks a chunked download. It verifies file sizes and CRCs by reading both completed files back from storage. Screenshots are in `tmp/features/`.

For the file and library suite, start `AGAVE_FILES=1 python3 test/sites.py` in another terminal. Use a fresh emulator data partition. Run the following from the project directory and repeat with s75. The fixture reads back saved files on the device and compares their lengths and CRC32 checksums with the server fixtures in the test driver.

```sh
mkdir -p tmp/features
make -j8 FW89="$FW" build/fixture.pkg89
PACKAGE="$PWD/build/fixture.pkg89" bash test/boot.sh el71
python3 test/files.py el71
```

Stop that test server before starting the separate layout and forms suite.

For repeatable network tests, run `python3 test/sites.py` in another terminal. This serves test pages on loopback port 8891 through the emulator's slirp host address. It is only a test origin. The fixture package changes the first home link to that origin.

```sh
make -j8 FW89="$FW" build/fixture.pkg89
for board in el71 s75; do
    PACKAGE="$PWD/build/fixture.pkg89" bash test/boot.sh "$board"
    python3 test/smoke.py "$board"
    (cd "$FW" && .venv/bin/python tools/emu/emu.py stop "agave-$board")
done
```

Inspect `tmp/*-resources.png` for the green JS 42 heading, orange and teal PNG and wrapped table. The Forms link uses a delayed timer, a JSON response, a visit counter, and GET and POST forms. In `tmp/*-form.png` look for Timer OK, Visit 1 and JSON 73. POST runs before reloading the page with cookies enabled. GET runs after reload and should display the edited value and Cookie yes. The Loop, Large and Plain links exercise interruption, fallback and a literal script tag in text/plain.

### Bluetooth stall test

With the FW89 emulator Bluetooth test tools and a gzip HTML response larger than 21 KiB that fits in the browser, run the following from the app checkout. The default test expects a graphical page. For the second test use a page with readable text in the first 21 KiB. Change the board to s75 for the smaller display.

```sh
board=el71
make -j8 FW89="$FW" build/pan.pkg89
"$FW/.venv/bin/python" "$FW/tools/fw89.py" flash --board "$board" --debug --package "$PWD/build/pan.pkg89" --out "$PWD/tmp/$board-pan.bin"
"$FW/.venv/bin/python" test/pan.py "$board" "tmp/$board-pan.bin" page.html.gz
"$FW/.venv/bin/python" test/pan.py "$board" "tmp/$board-pan.bin" page.html.gz --twice
```

## Footprint and limits

Measured on the EL71 and S75 emulators with the default installed apps. Sizes in bytes except where stated. The module store includes alignment, import and installation overhead.

| Measurement | Agave |
| --- | ---: |
| Packaged ELF | 3,393,616 |
| pkg89 download | 1,451,830 |
| Installed code reported by FW89 | 2,265,492 |
| ELF .data + .bss | 39,508 |

Compared with 1.10, the package shrinks by 228,528 bytes. Static data increases by 2,940 bytes including the worker's 128-entry glyph cache. During a retry the browser retains the interrupted response until it can choose a body. For the 21 KiB stall this also keeps the original receive allocation alive while the second request runs.

The ARM build reserves 25,952 bytes in the app UI allocation for the six-entry download manager. An active download adds a 32 KiB thread stack, a 10,456-byte request object and an initial 12 KiB receive buffer, plus socket, filesystem and TLS costs. Peak RAM use varies with the page and the server response. A simultaneous page request has its own allocations. Gzip responses need extra decoding memory.

In the 1.1 fixture tests, the wide page without subresources peaked at 644,714 bytes of tracked renderer allocations on EL71 with scripts disabled and 719,280 with scripts enabled. S75 measured 643,135 and 717,701. At first paint with scripts, CSS and PNG the figures were 875,942 and 874,363 bytes respectively. These peaks include the renderer's allocation headers. Additional costs include two RGB565 surfaces (in 1.14 these reserve the full display, 307,200 bytes on EL71 and 92,928 on S75), a 128 KiB worker stack, a 32 KiB fetch stack during requests, HTML, link copies, network/TLS buffers, SDK decoder memory, allocator overhead, the UI and about 42 KiB when the optional site store is allocated.

* The renderer has a 6 MiB allocation budget per document. A failed allocation discards the page engine and tries text. The worker owns the engine and all its mutable state. Closing waits for worker and network cleanup before the installed module is unmapped.
* The retained body limit is 384 KiB. Input may be truncated. For gzip HTML, the decoder can skip oversized inline scripts or styles crossing that boundary and process up to 2.25 MiB per decode attempt. These shortened documents stay in the text reader even if scripts are enabled. Stylesheets and scripts over 96 KiB and inline images over 192 KiB are rejected. Links are capped at 192 in graphics and 32 in text. The Back stack holds eight addresses.
* QuickJS uses a 1 MiB heap limit and a 56 KiB stack limit. Its interrupt handler checks a 2.5 second rendering deadline excluding resource waits. This is a cooperative check. Each idle dispatch has a separate 250 ms interrupt deadline.
* This is an experimental browser. Sites requiring modern web APIs, cross-origin resources, extensive live updates, streaming or service workers may render incompletely or fail. Font coverage is limited. The native engine shares firmware memory and has no browser process sandbox. Use trusted pages. Disable JavaScript in Options to reduce memory use and allow the lightweight layout fallback.
* Verification used EL71 and S75 emulators, including packages installed through Files and packages preinstalled during flash creation. No physical phone was available for verification.
