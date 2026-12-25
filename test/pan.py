# SPDX-License-Identifier: MIT
"""Stall an HTML GET at 21 KiB on the FW89 test NAP with the modem disabled."""
import argparse
import gzip
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import time

fw = Path(os.environ["FW"]).resolve()
sys.path.insert(0, str(fw / "test/emu"))
import bluetooth_test as bt
import bt_nap as nap

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("board", choices=("el71", "s75"))
parser.add_argument("flash", type=Path, help="test flash with build/pan.pkg89")
parser.add_argument("response", type=Path, help="gzip HTML body larger than 21 KiB")
parser.add_argument("--twice", action="store_true", help="also stall the retry")
args = parser.parse_args()
out = args.flash.resolve().parent
tag = args.board + ("-twice" if args.twice else "-pan")
name = "agave-" + tag
cut = 21 * 1024
body = args.response.read_bytes()
assert len(body) > cut
size = len(gzip.decompress(body))
header = (b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Encoding: gzip\r\n"
          b"Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n%x\r\n" % len(body))
reply = header + body + b"\r\n0\r\n\r\n"
streams = {}
original = nap.http


def http(src, dst, data):
    # Keep FW89's SYN/FIN handling. Its SYN-ACK starts at sequence 123456.
    # Serve one segment per ACK and leave the socket open at the cutoff.
    if len(data) < 20:
        return None
    sport, port, seq, ack, offset, flags = struct.unpack_from("!HHIIBB", data)
    if port != 80 or flags & 4:
        return None
    if flags & 3:
        return original(src, dst, data)
    req = data[(offset >> 4) * 4:]
    if req.startswith(b"GET / HTTP"):
        streams.setdefault(sport, len(streams))
        seq += len(req)
    if sport not in streams:
        return None
    pos = ack - 123457
    limit = len(header) + cut if args.twice or streams[sport] == 0 else len(reply)
    if pos < 0 or pos >= limit:
        return None
    part = reply[pos:min(limit, pos + 1050)]
    packet = struct.pack("!HHIIBBHHH", 80, sport, ack, seq & 0xffffffff,
                         0x50, 0x18, 8192, 0, 0) + part
    pseudo = dst + src + struct.pack("!HH", 6, len(packet))
    checksum = struct.pack("!H", nap.check(pseudo + packet))
    return nap.ipv4(6, src, packet[:16] + checksum + packet[18:], dst)


def test(phone):
    assert phone.wait(re.compile(rb"fw89_main: ui 0\r?\n"), 0, 90)
    if b"input: END held at start" in phone.log.read_bytes():
        assert phone.wait(re.compile(rb"input: END released"), 0, 60)
    assert not phone.command("test-cfg trace=1 hold=1 noanim=1 lang=en theme=dark")

    def keys(*sequence):
        for key in sequence:
            error = phone.key(key)
            assert not error, (key, phone.path, error)

    keys("center", "hash", "up", "center", "center")
    bt.check_screen(phone, "on")
    keys("down", "center")
    bt.check_screen(phone, "found")
    start = phone.size()
    keys("down", "center", "soft_left")
    assert phone.wait(re.compile(rb"ui: shown bt-incoming"), start)
    keys(*"1234", "center")
    assert phone.wait(re.compile(rb"ui: shown settings/bt-device"), start)
    keys("down", "center", "down", "down", "down", "center", "center")
    bt.check_screen(phone, "connected")
    bt.network(phone, True)
    keys("end", "center", "7", "center")
    assert phone.wait(re.compile(rb"agave: paint"), start)
    start = phone.size()
    keys("6", "center")
    result = phone.wait(re.compile(rb"agave: (?:reader|failed|paint|plain text)[^\r\n]+"), start, 180)
    log = phone.log.read_bytes()[start:]
    assert result and log.count(b"agave: retry after 21504 bytes") == 1, log[-500:]
    if args.twice:
        assert b"reader Partial: disconnected" in result.group()
    else:
        assert b"agave: response 200 bytes=%d\r" % size in log and b"paint" in result.group()
    print(result.group().decode())
    time.sleep(2)
    assert bt.emu_ok("shot", name, out / (tag + ".png"))


nap.http = http
with tempfile.TemporaryDirectory(dir=fw / "tmp") as temp:
    with bt.peer(Path(temp) / "peer", nap_pin="1234") as (path, addr):
        bt.run(bt.EMU + ["start", name, "--device", "siemens-" + args.board,
                         "--flash", args.flash.resolve(), "--serial", "--accessory", "none",
                         "--gsm", "off", "--bt-socket", path])
        phone = bt.Phone(name, args.board)
        try:
            test(phone)
        finally:
            bt.emu_ok("stop", name)
            lines = phone.log.read_bytes().splitlines()
            (out / (tag + "-serial.txt")).write_bytes(
                b"\n".join(line for line in lines if b"agave:" in line) + b"\n")
