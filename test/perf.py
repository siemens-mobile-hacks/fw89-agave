# SPDX-License-Identifier: MIT
"""Run with AGAVE_PERF=1 test/sites.py and a fresh timed fixture."""
import time

from scroll import board, shot, step


def select(key, index):
    m = step(key)
    assert int(m[2]) == index and int(m[3]) == 0, m.group()


time.sleep(4)
select("6", 0)
step("kp_enter", "agave: image 36x12")
time.sleep(1)
for _ in range(4):
    step("9", r"render (\d+) ms")
shot("top")
select("6", 0)
for _ in range(2):
    for key, index in (("6", 1), ("6", 2), ("4", 1), ("4", 0)):
        select(key, index)
select("6", 1)
select("6", 2)
shot("third")
y = 0
for key in ("down", "up"):
    for i in range(8):
        prev = y
        y = int(step(key)[3])
        if key == "down":
            assert y == prev + 36
        else:
            assert y < prev
    shot(key)
page = {"el71": 222, "s75": 104}[board]
for i in range(3):
    assert int(step("8")[3]) == y + page
    shot(f"jump{i}")
    assert int(step("2")[3]) == y
    shot(f"return{i}")

# Cross the end of the row ring, then mix partial hits with full misses.
for i, key in enumerate(("8", "8", "8", "down", "up", "2", "2", "2", "8")):
    y += {"8": page, "2": -page, "down": 36, "up": -36}[key]
    assert int(step(key)[3]) == y
    shot(f"wrap{i}")
