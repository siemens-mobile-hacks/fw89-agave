# SPDX-License-Identifier: MIT
"""Local slirp origin for the emulator test package."""
import gzip
import struct
import zlib


def swatch():
    """Small RGB PNG used to check the firmware decoder."""
    def chunk(tag, body):
        return (struct.pack(">I", len(body)) + tag + body
                + struct.pack(">I", zlib.crc32(tag + body)))

    header = struct.pack(">IIBBBBB", 36, 12, 8, 2, 0, 0, 0)
    pixels = (b"\0" + b"\xff\x80\0" * 18 + b"\x00\x90\x80" * 18) * 12
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PAGES = {
    "/mark.png": swatch(),
    "/wide": """<!doctype html><meta charset=utf-8>
        <link rel="stylesheet" href="/colors.css">
        <body style="width:850px">
        <div id="badge">Static</div><img src="/mark.png">
        <script>document.getElementById('badge').textContent='JS '+(6*7)</script>
        <table width=800><tr><td>Left column</td><td>Right column</td></tr></table>
        <pre>ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijk</pre>
        <div style="white-space:nowrap">One two three four five six seven eight nine ten.</div>
        <a href="/loop">Loop</a> <a href="/large">Large</a> <a href="/plain">Plain</a>
        </body>""",
    "/colors.css": "#badge { background: #195948; color:white }",
    "/loop": "<p>Before loop</p><script>while(true){}</script><p>After loop</p>",
    "/large": "<h1>Heavy page</h1>" + "<p>Line</p>" * 14000,
    "/plain": "<script>while(true){}</script> plain text",
}


class Site(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/":
            self.send_response(302)
            self.send_header("Location", "/wide")
            self.end_headers()
            return
        if self.path not in PAGES:
            self.send_error(404)
            return
        mime = {"/mark.png": "image/png", "/colors.css": "text/css", "/plain": "text/plain"}
        body = PAGES[self.path]
        data = gzip.compress(body if isinstance(body, bytes) else body.encode())
        self.send_response(200)
        self.send_header("Content-Type", mime.get(self.path, "text/html"))
        self.send_header("Content-Encoding", "gzip")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", 8891), Site).serve_forever()
