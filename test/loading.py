# SPDX-License-Identifier: MIT
"""Run with the timed fixture and AGAVE_LOADING=1 test/sites.py."""
import os
from pathlib import Path
import re
import subprocess
import sys
import time

fw = Path(os.environ["FW"]).resolve()
board, run = sys.argv[1:3]
name = "agave-" + board
serial = fw / "build/run" / name / "serial.log"


def emu(command, *args):
    subprocess.run([".venv/bin/python", "tools/emu/emu.py", command, name, *args],
                   check=True, cwd=fw)


def step(key, pattern=r"navigation (\d+) ms focus=(-?\d+) y=(\d+)"):
    start = serial.stat().st_size
    emu("key", key + ":90")
    deadline = time.monotonic() + 100
    while time.monotonic() < deadline:
        with serial.open("rb") as stream:
            stream.seek(start)
            log = stream.read().decode(errors="replace")
        m = re.search(pattern, log)
        if m:
            print(key, m.group(), flush=True)
            time.sleep(.15)
            return m
        time.sleep(.1)
    raise RuntimeError(log[-700:])


def shot(tag):
    emu("shot", str(Path("tmp", f"{board}-{run}-{tag}.png").resolve()))


time.sleep(4)
for tag in ("fixed", "stream"):
    step("6")
    start = serial.stat().st_size
    emu("key", "kp_enter:100")
    time.sleep(.9)
    shot(tag + "-wait")
    time.sleep(3.4)
    shot(tag)
    time.sleep(.6)
    shot(tag + "-next")
    deadline = time.monotonic() + 45
    while time.monotonic() < deadline:
        log = serial.read_bytes()[start:]
        if b"agave: response 200 bytes=8192" in log and b"agave: paint" in log.split(b"agave: response 200 bytes=8192")[-1]:
            break
        time.sleep(.2)
    else:
        raise RuntimeError(log[-700:])
    time.sleep(.6)
    shot(tag + "-done")
step("6")
step("kp_enter", "agave: failed err=")
time.sleep(1)
shot("error")
step("f1", r"ui: shown agave/page\+sheet")
step("kp_enter", "ui: shown agave/editor")
shot("edit-failed-address")
# Submitting the prefilled address must reach /disconnect again, not the previous page.
step("kp_enter", "agave: failed err=")
time.sleep(1)
step("f1", r"ui: shown agave/page\+sheet")
step("2", "agave: failed err=")
time.sleep(1)
shot("error-retry")
emu("key", "f2:100")
time.sleep(.7)
shot("restored")
for label, size, filename in (("download", 8192, "manual.pdf"), ("unknown", 0, "stream.bin")):
    step("6")
    step("1", "agave: list Download link count=3")
    emu("key", "kp_enter:100")
    time.sleep(.8)
    step("kp_enter", f"agave: download started total={size}")
    time.sleep(2)
    shot(label)
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        if f"agave: saved /data/Downloads/{filename} bytes=8192" in serial.read_text(errors="replace"):
            break
        time.sleep(.5)
    else:
        raise RuntimeError(filename)
    step("f2", "ui: shown agave/page")
    time.sleep(.5)
