# SPDX-License-Identifier: MIT
"""Run after boot.sh with the fixture package and test/sites.py running."""
import os
from pathlib import Path
import re
import subprocess
import sys
import time

fw = Path(os.environ["FW"]).resolve()
board = sys.argv[1]
name = "agave-" + board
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
                    emu("shot", str(Path("tmp", board + "-" + shot + ".png").resolve()))
                return match
            time.sleep(.2)
    raise RuntimeError(f"{keys}: expected {pattern}, got {log[-700:]}")


time.sleep(1)
step("6", "agave: navigation .*links=4 fit=1 js=1")
page = step("kp_enter", r"agave: paint (\d+)x\d+ viewport=(\d+)x\d+ xy=0,0 links=4 fit=1 js=1", "fit")
assert int(page[1]) <= int(page[2])
full, normal = {"el71": ("240x320", "240x246"), "s75": ("132x176", "132x128")}[board]
step("f1 2", f"agave: paint .*viewport={full} ", "fullscreen")
step("f1 2", f"agave: paint .*viewport={normal} ", "windowed")
step("6", "agave: navigation .*links=4")
step("6", "agave: navigation .*links=4")
step("1", "agave: list Download link count=4", "download-link")
step("f2", "ui: shown agave/page")
step("f1 down down kp_enter", r"agave: paint 85\d+x.*fit=0", "original")
step("right", "agave: navigation .*y=0 x=48")
step("f1 down down kp_enter", "agave: paint .*xy=0,0.*fit=1")
settings = "f1 up up up kp_enter "
js_menu = settings + "1"
step(js_menu, "agave: paint .*fit=1 js=0", "scripts-off")
step(js_menu, "agave: paint .*fit=1 js=1", "js")
step("9", "agave: paint .*fit=1 js=0")
step("9", "agave: paint .*fit=1 js=1")
step("7", "agave: reader Text view")
step("7", "agave: paint .*links=4")
step(settings + "2", r"agave: image 36x12[\s\S]*?agave: paint [^\r\n]*", "resources")
step("4", "agave: navigation .*links=4")
step("kp_enter", "agave: paint .*links=4")
step(settings + "5", "agave: paint .*links=4")
time.sleep(4)
emu("shot", str(Path("tmp", board + "-form.png").resolve()))
step(settings + "6", r"ui: shown agave/page\+dialog", "cookies")
step("f1", "agave: clear cookies ok=1")
step("4", "agave: navigation .*links=4")
step("kp_enter", "agave: paint .*links=0", "post")
step("f2", "agave: paint .*links=4")
step("6", "agave: navigation .*links=4")
step("kp_enter", "ui: shown agave/editor")
step("2", "ui: shown agave/editor")
time.sleep(1)
step("kp_enter", "agave: paint .*links=4")
step("3", "agave: paint .*links=0", "get")
step("f2", "agave: paint .*links=4")
step(settings + "7", r"ui: shown agave/page\+dialog")
step("f1", "agave: paint .*links=4")
step("f2", "agave: paint .*links=4")
step("f2", "agave: paint .*links=4")
step("f2", "program: agave unloaded")
step("kp_enter", "agave: paint .*links=4 fit=1 js=1")
