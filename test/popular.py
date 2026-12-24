# SPDX-License-Identifier: MIT
"""Run after test/boot.sh with build/popular.pkg89. Pass board, directory and two-digit site IDs."""
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

board, folder, *keys = sys.argv[1:]
if board not in ('el71','s75') or not keys or any(not re.fullmatch(r'[0-9]{2}', k) or not 1 <= int(k) <= 50 for k in keys):
    sys.exit('pass el71 or s75, output directory and site IDs 01 to 50')
fw = Path(os.environ['FW']).resolve()
name = 'agave-' + board + os.getenv('SUFFIX', '')
run = fw/'build/run'/name
log = (run/'serial.log').open('rb')
out = Path(folder).resolve()
out.mkdir(parents=True, exist_ok=True)


def emu(cmd, arg):
    subprocess.run(['.venv/bin/python', 'tools/emu/emu.py', cmd, name, arg],
                   cwd=fw, check=True, stdout=subprocess.DEVNULL)


def sample():
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(str(run/'serial-in.sock'))
        s.sendall(b'fw89 heap\r')
    time.sleep(.8)


def read(start):
    log.seek(start)
    return log.read().decode(errors='replace')


def press(key):
    start = log.seek(0, 2)
    emu('key', key + ':110')
    sample()
    if 'woke the screen' in read(start):
        emu('key', key + ':110')
    return start


def heaps(data):
    return [tuple(map(int, m)) for m in re.findall(r'fw89: heap used=(\d+) free=(\d+) largest=(\d+)', data)]


def capture(stem, start, base):
    # Sustained GPRS transfers can take more than ten minutes.
    deadline = time.monotonic() + 900
    while time.monotonic() < deadline:
        sample()
        data = read(start)
        if re.search(r'agave: (paint|reader|failed|plain text)', data):
            break
        if re.search(r'Data abort|panic:', data):
            raise RuntimeError(data[-800:])
    else:
        raise RuntimeError(data[-800:])
    time.sleep(.75)
    sample()
    sample()
    data = read(start)
    emu('shot', str(out / (stem + '.png')))
    stats = heaps(data)
    lines = re.findall(r'agave: [^\r\n]+', data)
    print(lines, len(stats), max(stats), stats[-1])
    with (out / (stem + '.txt')).open('w') as f:
        print(*lines, sep='\n', file=f)
        print('home', base, file=f)
        print('peak', max(stats), file=f)
        print('settled', stats[-1], file=f)
        print('samples', len(stats), file=f)
    return data


for key in keys:
    stem = board + '-' + key
    start = log.seek(0, 2)
    sample()
    sample()
    for _ in range(12):
        if heaps(read(start)):
            break
        sample()
    if not heaps(read(start)):
        raise RuntimeError('No firmware heap response')
    base = heaps(read(start))[-1]
    print(stem, base)
    press(key[0])
    start = press(key[1])
    data = capture(stem, start, base)
    assert f'agave: test {int(key)}' in data
    if 'agave: failed' in data:
        continue
    start = press('f2')
    for _ in range(90):
        if 'agave: paint' in read(start):
            break
        time.sleep(.25)
    else:
        raise RuntimeError(read(start)[-800:])
    time.sleep(.65)
