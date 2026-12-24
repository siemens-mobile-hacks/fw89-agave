# SPDX-License-Identifier: MIT
"""Run after boot.sh with the fixture package and AGAVE_FILES=1 test/sites.py running."""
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
static = os.getenv("STATIC") == "1"
out = Path("tmp", "features-static" if static else "features")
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
    # The static edition omits the JavaScript switch at position 4.
    keys = "up " * (19 - i) if i > 9 else "down " * (i - int(static and i > 4))
    step("f1 " + keys + "kp_enter", pattern, shot)


sample = b"a\0b" + bytes(range(256))*4
time.sleep(1)
step("6", "agave: paint")
step("kp_enter", "agave: paint .*links=3", "page")
menu(10, "agave: bookmarks 1 err=0", "added")
menu(13, saved(PAGES["/gallery"].encode(), "10.0.2.2.html"), "html")
menu(14, "agave: list Download link count=3", "downloads")
step("kp_enter", saved(sample, "sample.bin"), "file")
step("6", "agave: paint .*links=3")
step("kp_enter", r"ui: shown agave/page\+dialog", "confirm")
step("f1", saved(sample, "sample-1.bin"), "duplicate")
menu(14, "agave: list Download link count=3")
step("down kp_enter", "agave: save failed", "failed")
menu(12, "agave: list Images count=1", "images")
step("kp_enter", "agave: picture 36x12 png", "picture")
menu(13, saved(PAGES["/mark.png"], "mark.png"), "saved")
step("f2", "agave: paint .*links=3")
step("f2", "agave: paint .*links=4")
step("f2", "program: agave unloaded")
step("kp_enter", "agave: paint .*links=4")
menu(11, "agave: list History count=2", "history")
step("f2", "ui: shown agave/page")
menu(9, "agave: list Bookmarks count=1", "bookmarks")
step("kp_enter", "agave: paint .*links=3")
menu(10, "agave: bookmarks 0 err=0")
menu(16, r"ui: shown agave/page\+dialog")
step("f1", "agave: history cleared err=0")
