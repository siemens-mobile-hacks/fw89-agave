# SPDX-License-Identifier: MIT
"""Run with AGAVE_INLINE=1 test/sites.py and a fresh fixture boot."""
import time

from scroll import board, emu, serial, shot, step


time.sleep(4)
step("6")
start = serial.stat().st_size
step("kp_enter", "agave: paint .*links=1.*js=1")
deadline = time.monotonic() + 90
while time.monotonic() < deadline:
    if serial.read_bytes()[start:].count(b"agave: image 36x12") == 2:
        break
    time.sleep(.2)
else:
    raise RuntimeError("Both local and cross-origin images should decode")
time.sleep(.8)
shot("styles")
step("9", r"agave: image 36x12[\s\S]*?agave: image 36x12[\s\S]*?agave: paint .*js=0")
time.sleep(.6)
shot("reflow")
for label, count in (("hidden", 3), ("shown", 3), ("unstyled", 4)):
    for key in ["f1", "up", "up", "up", "kp_enter"] + ["down"] * (count - 1):
        emu("key", key + ":100")
        time.sleep(.4)
    start = serial.stat().st_size
    step("kp_enter", "agave: paint .*links=1")
    n = serial.read_bytes()[start:].count(b"agave: image 36x12")
    assert n == (0 if label == "hidden" else 2), (board, label, n)
    time.sleep(.6)
    shot(label)
