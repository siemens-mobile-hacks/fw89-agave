# fw89-agave

Agave as an installable FW89 keypad browser. It connects directly over HTTP or HTTPS. Rendering, text extraction, image decoding and optional JavaScript all run on the phone.

Choose **agave.pkg89** for optional JavaScript or **agave-static.pkg89** for the smaller build without the VM. Both install as Agave 1.0 with ID `agave`. Install one edition at a time. Open the package in Files on a pkg89-capable firmware, or use the tested flash-image workflow below.

## Controls

| Key | Action |
| --- | --- |
| 0 | Edit the address. A bare host uses HTTPS. |
| 1 | Switch between Fit width and Original layout. |
| Up / Down | Scroll vertically. |
| Left / Right | Select links in Fit width, pan in Original layout. |
| 2 / 8 | Previous / next screen, or previous / next text chunk in the reader. |
| 4 / 6 | Previous / next link in graphics mode. |
| Center | Open the highlighted link or show the link list. |
| 5 | Show the link list, including in the text reader. |
| 7 | Switch between graphics and text. |
| 9 | Toggle JavaScript in the standard edition. |
| Left softkey | Options, including Load resources, Reload, Home and Close. |
| Right softkey | Stop, Back or Exit. Back fetches the previous address again. |

Fit width is on by default. It stacks table cells, wraps long strings, removes fixed widths and disables sideways navigation. If the result still exceeds the panel width, Agave uses the native text reader. Original layout restores the site's dimensions. Changing rendering options rebuilds the current document from its downloaded bytes and can rerun enabled scripts and resource requests.

Scripts and site resources start off. **Load resources** allows up to six same-origin CSS, image or script requests. Scripts also require key 9. The firmware decoder supplies a bounded RGB565 first frame for supported images. HTTPS redirects to HTTP are refused.

## Build

Tested with local FW89 main `846ec23021243d76c502f389e2fff63b9f7e2cf8`, SDK 0.73, Linux, GNU Make, Bash, Python 3.12+, CMake, Ninja, curl, GNU binutils, arm-none-eabi GCC/G++ 14.2.1 and newlib. Start in the FW89 checkout with its documented environment and your own board inputs configured.

```sh
.venv/bin/python tools/fw89.py build --board el71 --board s75 --debug -j8
export FW="$PWD"
cd ../fw89-agave
make -j8 FW89="$FW" check
make -j8 FW89="$FW" JS=0 check
```

The default SDK is `$FW/build/sgold2-240x320-debug/sdk`. Set SDK to another generated SDK path if needed. The first build downloads a pinned archive and checks SHA-256. For an offline rebuild with the same original tarball, export AGAVE_ARCHIVE to its absolute filename. Use separate fresh output directories when changing SDK or toolchain, for example by moving build and build-static aside. Make check compares both ELF files at every relocation and runs native URL and text reader tests.

The release bundle includes the upstream source subset used by both builds. To use this copy or relink a modified library, export AGAVE_SOURCE to the absolute path of the extracted agave-d118... directory before a fresh build. This explicit local override bypasses the archive digest check. See THIRD_PARTY.md.

## Emulator

With FW still exported, the following commands create a local test flash, boot it and launch Agave from Apps. They expect FW89's default app set, menu layout and emulator setup. The script reuses the named agave-el71 or agave-s75 emulator. Keep flash images private.

```sh
bash test/boot.sh el71
PACKAGE="$PWD/agave-static.pkg89" bash test/boot.sh s75
```

For repeatable network tests, run `python3 test/sites.py` in another terminal. This serves test pages on loopback port 8891 through the emulator's slirp host address. It is only a test origin. The fixture package changes the first home link to that origin.

```sh
make -j8 FW89="$FW" build/fixture.pkg89
for board in el71 s75; do
    PACKAGE="$PWD/build/fixture.pkg89" bash test/boot.sh "$board"
    python3 test/smoke.py "$board"
    (cd "$FW" && .venv/bin/python tools/emu/emu.py stop "agave-$board")
done
```

Inspect tmp/*-resources.png for the green JS 42 heading, orange and teal PNG and wrapped table. The Loop, Large and Plain links exercise interruption, fallback and a literal script tag in text/plain.

## Footprint and limits

Measured on the EL71 and S75 emulators with the default installed apps. Sizes in bytes except where stated. The module store includes alignment, import and installation overhead.

| Measurement | Standard | Static |
| --- | ---: | ---: |
| pkg89 download | 1,655,770 | 1,241,347 |
| Installed code reported by FW89 | 2,555,132 | 1,953,004 |
| ELF .data + .bss | 27,288 | 5,828 |
| S75 module store free, KiB | 952 | 1,548 |
| EL71 module store free, KiB | 8,976 | 9,572 |

The wide page with CSS and PNG peaked at 800,299 bytes of tracked renderer allocations on EL71 with scripts disabled and 872,634 with scripts enabled. S75 measured 798,720 and 871,055. Static Hacker News used 1,568,596 bytes on EL71. These peaks include the renderer's allocation headers. Additional costs include two RGB565 surfaces (236,160 bytes on EL71 and 67,584 on S75), a 128 KiB worker stack, a 32 KiB fetch stack during requests, HTML, link copies, network/TLS buffers, SDK decoder memory, allocator overhead and the UI.

* The renderer has a 6 MiB allocation budget per document. A failed allocation discards the page engine and tries text. The worker owns the engine and all its mutable state. Closing waits for worker and network cleanup before the installed module is unmapped.
* The page body limit is 384 KiB. Input may be truncated. Resources over 96 KiB are rejected. Links are capped at 192 in graphics and 32 in text. History holds eight addresses.
* QuickJS uses a 1 MiB heap limit and a 56 KiB stack limit. Its interrupt handler checks a 2.5 second rendering deadline excluding resource waits. This is a cooperative check. Script execution is limited to the initial render and a short event dispatch period.
* This is an experimental reader for HTML, text and links. Complex web apps, form submission, streaming, persistent cookies, web storage and general background JavaScript are outside the implemented feature set. Font coverage is limited. The native engine shares firmware memory and has no browser process sandbox. Use trusted pages and keep scripts off for ordinary reading.
* Verification used emulation and packages installed during flash creation. Physical phones and installation through the on-device Files UI remain untested.
