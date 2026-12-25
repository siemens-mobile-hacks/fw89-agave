# SPDX-License-Identifier: MIT
"""Compare test/perf.py logs and check page pixels against a full repaint."""
from pathlib import Path
import re
from statistics import median
import sys

from PIL import Image, ImageChops


def timings(tag, board):
    log = (root / f"{tag}-{board}").read_text()
    # Stop after the three round trips. The wrap checks include uncached jumps.
    log = log.split("-return2.png")[0]
    nav = re.findall(r"(\w+) navigation (\d+) ms focus=(-?\d+) y=(\d+)", log)
    assert len(nav) == 34, (tag, board, len(nav))
    print(board, tag)
    for action, keys, n in (("select", ("4", "6"), 11), ("down", ("down",), 8),
                            ("up", ("up",), 8), ("revisit", ("8", "2"), 6)):
        values = [int(v) for k, v, _, _ in nav[1:] if k in keys]
        assert len(values) == n
        print(action, median(values), "ms", values)
    render = [int(v) for v in re.findall(r"9 render (\d+) ms", log)]
    assert len(render) == 4
    print("reflow", median(render), "ms", render)
    return [(k, focus, y) for k, _, focus, y in nav]


def pixels(tag, board, stage, top, height):
    with Image.open(root / f"{board}-{tag}-{stage}.png") as image:
        return image.convert("RGB").crop((0, top, image.width, top + height))


if __name__ == "__main__":
    root, baseline, current, reference = sys.argv[1:]
    root = Path(root)
    stages = ["top", "third", "down", "up"]
    stages += [f"{key}{i}" for i in range(3) for key in ("jump", "return")]
    stages += [f"wrap{i}" for i in range(9)]
    for board, top, height in (("el71", 48, 246), ("s75", 32, 128)):
        assert timings(baseline, board) == timings(current, board)
        for stage in stages:
            actual = pixels(current, board, stage, top, height)
            expected = pixels(reference, board, stage, top, height)
            diff = ImageChops.difference(actual, expected).getbbox()
            assert diff is None, (board, stage, diff)
        print(board, len(stages), "page areas match the reference")
