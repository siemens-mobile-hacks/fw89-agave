# SPDX-License-Identifier: MIT
"""Run after boot.sh with the fixture package and AGAVE_FILES=1, AGAVE_PROGRESS=1 or AGAVE_QUEUE=1 test/sites.py running."""
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import zlib
from sites import PAGES

fw = Path(os.environ["FW"]).resolve()
board = sys.argv[1]
name = "agave-" + board
out = Path("tmp", "features")
out.mkdir(parents=True, exist_ok=True)
serial = fw / "build/run" / name / "serial.log"


def emu(command, *args):
    subprocess.run([".venv/bin/python", "tools/emu/emu.py", command, name, *args],
                   check=True, cwd=fw)


def step(keys, pattern, shot=None):
    start = serial.stat().st_size
    for key in keys.split():
        emu("key", key + ":110")
        time.sleep(.5)
    deadline = time.monotonic() + 90
    with serial.open("rb") as stream:
        stream.seek(start)
        log = ""
        while time.monotonic() < deadline:
            log += stream.read().decode(errors="replace")
            if "Data abort" in log or "panic:" in log:
                raise RuntimeError(log[-900:])
            match = re.search(pattern, log)
            if match:
                print(board, keys, match.group(0).splitlines()[-1], flush=True)
                # The page thread publishes before the next UI timer tick.
                time.sleep(.8)
                if shot:
                    emu("shot", str((out / (board + "-" + shot + ".png")).resolve()))
                return match
            time.sleep(.2)
    raise RuntimeError(f"{keys}: expected {pattern}, got {log[-700:]}")


def saved(data, suffix):
    check = f"agave: readback {len(data)} {zlib.crc32(data):08x}"
    return check + r"[\r\n]+agave: saved /data/Downloads/" + re.escape(suffix) + " bytes=" + str(len(data))


def menu(i, pattern, shot=None):
    keys = "up " * -i if i < 0 else "down " * i
    step("f1 " + keys + "kp_enter", pattern, shot)


sample = b"a\0b" + bytes(range(256))*4
time.sleep(1)
step("6", "agave: navigation")
if os.getenv("AGAVE_QUEUE"):
    step("kp_enter", "agave: paint .*links=3")
    step("6", "agave: navigation .*links=3")
    step("1", "agave: list Download link count=3")
    step("kp_enter", "ui: shown agave/folder-pick", "destination")
    step("down kp_enter", "ui: shown agave/folder-pick", "phone")
    step("f1", "agave: download started total=16064", "active")
    step("f2", "ui: shown agave/page")
    step("6", "agave: navigation .*links=3", "browsing")
    menu(-2, "ui: shown agave/downloads", "manager")
    step("kp_enter", "ui: shown agave/transfer")
    paused = step("f1 kp_enter", r"agave: download Paused offset=([1-9][0-9]*)", "paused")
    step("f1 kp_enter", f"agave: resumed at {paused[1]} of 16064", "resumed")
    step("", saved(bytes(range(251)) * 64, "range.bin").replace("/Downloads/", "/"), "complete")
    step("f2", "ui: shown agave/downloads")
    step("f2", "ui: shown agave/page")
    step("1", "agave: list Download link count=3")
    step("kp_enter kp_enter", "agave: download started total=16064")
    step("f1 kp_enter", "agave: download Paused offset=[1-9]")
    step("f1 kp_enter", "agave: download restarting")
    step("f1 down kp_enter", "agave: download Cancelled", "cancelled")
    step("f2", "ui: shown agave/page")
    # Retry the cancelled URL, queue a second file, and make an independent page request.
    start = serial.stat().st_size
    step("1 kp_enter kp_enter", "agave: download started total=16064")
    step("f2", "ui: shown agave/page")
    step("1 up kp_enter kp_enter", "ui: shown agave/transfer", "queued")
    step("f2", "ui: shown agave/page")
    step("6", "agave: navigation .*links=3")
    step("kp_enter", "agave: plain text", "concurrent")
    menu(-2, "ui: shown agave/downloads", "queue")
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        with serial.open("rb") as stream:
            stream.seek(start)
            log = stream.read().decode(errors="replace")
        if "agave: saved /data/Downloads/range.bin" in log:
            break
        time.sleep(.5)
    assert log.index("agave: plain text") < log.index("agave: saved /data/Downloads/restart.bin")
    for filename in ("restart.bin", "range.bin"):
        assert re.search(saved(bytes(range(251)) * 64, filename), log)
    print(board, "background queue passed")
    sys.exit(0)

if os.getenv("AGAVE_PROGRESS"):
    step("kp_enter", "agave: paint .*links=2")
    data = bytes(range(256)) * 32
    for name_on_disk, shot in [("manual.pdf", "cancel"), ("manual.pdf", "progress"),
                               ("stream.bin", "unknown")]:
        if shot != "progress":
            step("6", "agave: navigation .*links=2")
        step("1", "agave: list Download link count=2")
        total = 0 if shot == "unknown" else len(data)
        step("kp_enter kp_enter", f"agave: download started total={total}")
        time.sleep(2)
        emu("shot", str((out / (board + "-" + shot + ".png")).resolve()))
        if shot == "cancel":
            step("f1 down kp_enter", "agave: download Cancelled", "cancelled")
        else:
            step("", saved(data, name_on_disk), shot + "-saved")
        step("f2", "ui: shown agave/page")
    sys.exit(0)

step("kp_enter", "agave: paint .*links=3", "page")
menu(6, "agave: bookmarks 1 err=0", "added")
menu(-6, saved(PAGES["/gallery"].encode(), "10.0.2.2.html"), "html")
menu(-5, "agave: list Download link count=3", "downloads")
step("kp_enter kp_enter", saved(sample, "sample.bin"), "file")
step("f2", "ui: shown agave/page")
step("6", "agave: navigation .*links=3")
step("kp_enter", r"ui: shown agave/page\+dialog", "confirm")
step("f1 kp_enter", saved(sample, "sample-1.bin"), "duplicate")
step("f2", "ui: shown agave/page")
step("6", "agave: navigation .*links=3")
step("1", "agave: list Download link count=3", "selected")
step("kp_enter kp_enter", "agave: save failed", "failed")
step("f2", "ui: shown agave/page")
menu(-7, "agave: list Images count=1", "images")
step("kp_enter", "agave: picture 36x12 png", "picture")
menu(-5, saved(PAGES["/mark.png"], "mark.png"), "saved")
step("f2", "agave: paint .*links=3")
step("f2", "agave: paint .*links=4")
step("f2", "program: agave unloaded")
step("kp_enter", "agave: paint .*links=4")
menu(3, "agave: list History count=2", "history")
step("f2", "ui: shown agave/page")
menu(2, "agave: list Bookmarks count=1", "bookmarks")
step("kp_enter", "agave: paint .*links=3")
menu(7, "agave: bookmarks 0 err=0")
step("f1 up up up kp_enter 8", r"ui: shown agave/page\+dialog")
step("f1", "agave: history cleared err=0")
