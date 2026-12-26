# SPDX-License-Identifier: MIT
"""Run after fixture boot, with port 8891 available and the phone registered."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
from urllib.parse import parse_qs, urlsplit
import time

from scroll import emu, shot, step

form = b"""<form action="/find">
<select name="sort"><option value="a">Alpha</option>
<optgroup label="Other"><option disabled>Skipped</option>
<option value="two words">Second option</option></optgroup></select>
<input name="query" value="abc">
<input type="hidden" name="token" value="a+b">
<input type="checkbox" name="extra" value="yes">
<input type="submit" value="Search"></form>
<form action="/post" method="post"><textarea name="message">hello</textarea>
<input type="password" name="password"><button type="submit">Send</button></form>"""
received = []


class Origin(BaseHTTPRequestHandler):
    def reply(self, data):
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/":
            self.reply(form)
        else:
            received.append(parse_qs(urlsplit(self.path).query))
            self.reply(b"<p>Search complete</p>")

    def do_POST(self):
        received.append(parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode()))
        self.reply(b"""<script>function changeStyle() {
            document.location='/style?name='+document.getElementById('style').value;
            }</script><select id="style" onchange="changeStyle()">
            <option value="light">Light</option><option value="dark">Dark</option></select>""")


def edit(tag):
    step("kp_enter", "ui: shown agave/editor")
    emu("key", "2:100")
    time.sleep(1.2)
    shot(tag)
    step("kp_enter", "agave: paint .*links=7")


with ThreadingHTTPServer(("127.0.0.1", 8891), Origin) as server:
    Thread(target=server.serve_forever, daemon=True).start()
    time.sleep(4)
    step("6")
    step("kp_enter", "agave: paint .*links=7")
    step("6")
    step("kp_enter", "agave: select count=2 selected=0")
    shot("select")
    emu("key", "down:100")
    time.sleep(.4)
    step("kp_enter", "agave: paint .*links=7")
    shot("chosen")
    step("kp_enter", "agave: select count=2 selected=1")
    step("f2", "ui: shown agave/page")
    step("6")
    edit("text")
    step("6")
    step("kp_enter", "agave: paint .*links=7")
    step("3", "agave: paint .*links=0")
    assert received == [dict(sort=["two words"], query=["abca"], token=["a+b"], extra=["yes"])]
    step("f2", "agave: paint .*links=7")
    for _ in range(2):
        step("6")
    edit("textarea")
    step("6")
    edit("secret")
    step("6")
    step("kp_enter", "agave: paint .*links=1")
    assert received[-1] == dict(message=["helloa"], password=["a"])
    step("6")
    step("kp_enter", "agave: select count=2 selected=0")
    emu("key", "down:100")
    time.sleep(.4)
    step("kp_enter", "agave: paint .*links=0")
    assert received[-1] == dict(name=["dark"])
    server.shutdown()
    emu("key", "f1:90")
    time.sleep(.5)
    emu("key", "up:90")
    time.sleep(.5)
    shot("exit")
    step("kp_enter", "program: agave unloaded")
