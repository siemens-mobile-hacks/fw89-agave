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
    # The step that first reaches a link can be shorter than 36 pixels.
    for _ in range(2):
        if last[2] == "0":
            break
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
    for key in ["f1", "up", "up", "up", "kp_enter", "down", "down"]:
        emu("key", key + ":90")
        time.sleep(.35)
    step("kp_enter", "agave: paint .*links=3")
    for i in range(3):
        link = step("6")
        assert int(link[2]) == i
    assert int(link[3]) > 0
    shot("alt")

    # Back uses the retained response. Preserve the last selection across
    # page jumps, then reacquire the first visible link in either direction.
    step("f2", r"agave: back cache hit[\s\S]*?agave: paint .*links=4")
    height = {"el71": 246, "s75": 128}[board]
    for direction in ("up", "down"):
        assert step("4")[2] == "3"
        for _ in range(10):
            result = step("left")
            assert result[2] == "3"
            if result[3] == "0":
                break
        assert result[3] == "0"
        assert step(direction)[2] == "0"
        jump = step("right")
        assert jump[2] == "0" and int(jump[3]) == height
        back = step("left")
        assert back[2] == "0" and back[3] == "0"
