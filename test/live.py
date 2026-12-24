# SPDX-License-Identifier: MIT
"""Run after test/boot.sh with build/live.pkg89. Start from Agave home."""
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

board, folder, keys = sys.argv[1:]
fw = Path(os.environ['FW']).resolve()
name = 'agave-' + board + os.getenv('SUFFIX', '')
run = fw/'build/run'/name
log = (run/'serial.log').open('rb')
out = Path(folder).resolve()
out.mkdir(parents=True, exist_ok=True)
names = 'home google wikipedia cpython hn python cnn portal github google-home'.split()


def emu(cmd, arg):
    subprocess.run(['.venv/bin/python', 'tools/emu/emu.py', cmd, name, arg],
                   cwd=fw, check=True, stdout=subprocess.DEVNULL)


def sample():
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(str(run/'serial-in.sock'))
        s.sendall(b'fw89 heap\r')
    time.sleep(.85)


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
    for _ in range(650):
        sample()
        data = read(start)
        if re.search(r'agave: (paint|reader|failed|plain text)', data):
            break
        if re.search(r'Data abort|panic:', data):
            raise RuntimeError(data[-800:])
    else:
        raise RuntimeError(data[-800:])
    time.sleep(1)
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
    stem = board + '-' + names[int(key)]
    start = log.seek(0, 2)
    sample()
    sample()
    base = heaps(read(start))[-1]
    print(stem, base)
    data = capture(stem, press(key), base)
    if 'agave: failed' in data:
        raise RuntimeError('Load failed for ' + stem)
    if key == '1' and 'agave: paint' in data:
        disabled = capture(stem + '-no-js', press('9'), base)
        if 'js=0' not in disabled and 'agave: reader' not in disabled:
            raise RuntimeError('JavaScript toggle failed')
        press('9')
        time.sleep(4)
    if key == '2' and 'agave: paint' in data and os.getenv('SCROLL'):
        for i in range(1, int(os.environ['SCROLL']) + 1):
            pos = press('8')
            time.sleep(.45)
            if 'agave: paint' not in read(pos):
                break
            emu('shot', str(out / f'{stem}-{i}.png'))
    start = press('f2')
    for _ in range(60):
        if 'agave: paint' in read(start):
            break
        time.sleep(.25)
    else:
        raise RuntimeError(read(start)[-800:])
    time.sleep(1)
    sample()
    sample()
    with (out / (stem + '.txt')).open('a') as f:
        print('returned', heaps(read(start))[-1], file=f)
