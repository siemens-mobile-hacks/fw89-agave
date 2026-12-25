# SPDX-License-Identifier: MIT
"""Run with the timed fixture and AGAVE_SCROLL=1 test/sites.py."""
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
    deadline = time.monotonic() + 60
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


if __name__ == "__main__":
    time.sleep(4)
    step("6")
    step("kp_enter", "agave: paint .*links=4")
    time.sleep(.9)
    shot("top")
    for i in range(3):
        assert int(step("6")[2]) == i
    shot("third")
    for i in range(8):
        assert int(step("down")[3]) == 36 * (i + 1)
    shot("scroll")
    for i in range(8):
        last = step("up")
    shot("back")

    assert last[2] == "0"
    assert step("down")[2] == "1"
    assert step("down")[2] == "2"
    assert step("up")[2] == "1"
    assert step("up")[2] == "0"
    step("kp_enter", r"agave: image 36x12")
    for i in range(3):
        link = step("6")
        assert int(link[2]) == i
    assert int(link[3]) > 0
    shot("bitmap")
    for key in ["f1"] + ["up"] * 2:
        emu("key", key + ":90")
        time.sleep(.35)
    step("kp_enter", "agave: paint .*links=3")
    for i in range(3):
        link = step("6")
        assert int(link[2]) == i
    assert int(link[3]) > 0
    shot("alt")
