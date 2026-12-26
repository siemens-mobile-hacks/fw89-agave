# SPDX-License-Identifier: MIT
"""Run with a fresh fixture boot and port 8891 free. See test/scroll.py."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
import time

from scroll import step
from sites import swatch


class Fixture(BaseHTTPRequestHandler):
    pictures = 0
    pages = 0

    def do_GET(self):
        picture = self.path == "/photo"
        if picture:
            Fixture.pictures += 1
            body = swatch()
        elif self.path == "/":
            Fixture.pages += 1
            body = b'<a href="/page">Next</a><img src="/photo">'
        else:
            body = b'<p>Page 2</p>'
        self.send_response(200)
        self.send_header("Content-Type", "image/png" if picture else "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        # Interrupt only the first image, after the headers and a few bytes.
        self.wfile.write(body[:14] if picture and Fixture.pictures == 1 else body)


with ThreadingHTTPServer(("127.0.0.1", 8891), Fixture) as server:
    Thread(target=server.serve_forever, daemon=True).start()
    time.sleep(4)
    step("6")
    step("kp_enter", r"agave: retry image[\s\S]*?agave: image 36x12")
    time.sleep(.7)
    step("6")
    step("kp_enter", "agave: paint .*links=0")
    step("f2", r"agave: back cache hit[\s\S]*?agave: image 36x12[\s\S]*?agave: paint .*links=1")
    assert Fixture.pages == 1 and Fixture.pictures == 2
    server.shutdown()
