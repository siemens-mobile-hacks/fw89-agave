# SPDX-License-Identifier: MIT
"""Local slirp origin for the emulator test package."""
import gzip
import os
import time
from urllib.parse import parse_qs, urlsplit
from html import escape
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
    "/perf": ('<style>body{background:#122337;color:white}a{color:#64ccff}</style>'
              '<h2>News</h2><a href="/a">First</a><br><a href="/b">Second</a><br>'
              '<a href="/c">Third</a><br><img src="/mark.png">'
              + ''.join(f'<div><b>Report {i}</b> from the region, with details.</div>' for i in range(42))
              + '<a href="/end">Last</a>'),
    "/inline": """<link rel="stylesheet" href="/colors.css">
        <div id="badge">Default CSS</div>
        <img data-src="http://10.0.2.2:8893/mark.png"><br>
        <img srcset="/mark.png 36w, /missing.png 120w"><br>
        <a href="/one">Link</a><script src="/blocked.js"></script>""",
    "/one": ('<a href="/alpha">Alpha</a><br><a href="/beta">Beta</a>'
             + '<p>Plain text between links.</p>' * 16
             + '<a href="/beta"> <picture><source srcset="/none" type="image/avif">'
               '<img src="/mark.png" alt="A long image description on two lines"></picture> </a>'),
    "/scroll": ('<div style="font-size:96px">Big type</div>'
                '<a href="/one">First</a><br><a href="/two">Second</a><br>'
                '<a href="/three">Third</a>'
                + ''.join(f'<div>Line {i} of text</div>' for i in range(40))
                + '<a href="/target">Last link</a>'),
    "/queue": '<a href="/range.bin">Range</a><p><a href="/restart.bin">Restart</a><p><a href="/plain">Browse</a>',
    "/progress": '<a href="/manual.pdf">Manual</a><p><a href="/stream.bin">Stream</a>',
    "/gallery": """<h1>Agave files</h1><img src="/mark.png" alt="Swatch">
        <p><a href="/sample.bin">Download sample</a></p>
        <p><a href="/broken.bin">Incomplete file</a></p>
        <p><a href="/plain">Text</a></p>""",
    "/mark.png": swatch(),
    "/wide": """<!doctype html><meta charset=utf-8>
        <link rel="stylesheet" href="/colors.css">
        <body style="width:850px">
        <div id="badge">Static</div><img src="/mark.png">
        <script>
        if (!(document.queryCommandSupported && document.queryCommandSupported('bold')) &&
            !(document.execCommand && document.execCommand('bold', false, '')))
            document.getElementById('badge').textContent='JS '+(6*7);
        </script>
        <table width=800><tr><td>Left column</td><td>Right column</td></tr></table>
        <pre>ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijk</pre>
        <div style="white-space:nowrap">One two three four five six seven eight nine ten.</div>
        <a href="/loop">Loop</a> <a href="/large">Large</a> <a href="/plain">Plain</a> <a href="/forms">Forms</a>
        </body>""",
    "/colors.css": "#badge { background: #195948; color:white }",
    "/loop": "<p>Before loop</p><script>while(true){}</script><p>After loop</p>",
    "/large": "<h1>Heavy page</h1>" + "<p>Line</p>" * 14000,
    "/sample.json": '{"value":73}',
    "/forms": """<body><div id='badge'>No timer</div>
        <script>
        setTimeout(function(){document.getElementById('badge').textContent='Timer OK'},1800);
        </script><div id='storage'>No storage</div>
        <script>var n=Number(localStorage.getItem('visits')||0)+1;
        localStorage.setItem('visits',n);
        document.getElementById('storage').textContent='Visit '+n;</script>
        <div id='json'>No fetch</div>
        <script>fetch('/sample.json').then(r=>r.json()).then(data=>{
          document.getElementById('json').textContent='JSON '+data.value
        }).catch(()=>{});</script>
        <form action='/echo' method='get'><input name='q' value='a b'><input type='submit' value='Find'></form>
        <form action='/echo' method='post'><input name='q' value='x+y'><button type='submit'>Send</button></form>
        </body>""",
    "/plain": "<script>while(true){}</script> plain text",
}


class Site(BaseHTTPRequestHandler):
    def echo(self, fields):
        q = escape(parse_qs(fields).get("q", [""])[0])
        cookie = "yes" if "sample=ok" in self.headers.get("Cookie", "") else "no"
        result = f"<p>{self.command} {q}</p><p>Cookie {cookie}</p>".encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(result)))
        self.end_headers()
        self.wfile.write(result)

    def do_POST(self):
        if self.path == "/echo":
            self.echo(self.rfile.read(int(self.headers["Content-Length"])).decode())
        else:
            self.send_error(404)

    def do_GET(self):
        if self.path == "/" and os.getenv("AGAVE_PERF"):
            self.path = "/perf"
        if self.path == "/" and os.getenv("AGAVE_INLINE"):
            self.path = "/inline"
        if os.getenv("AGAVE_LOADING"):
            if self.path == "/disconnect":
                self.close_connection = True
                return
            if self.path in ("/", "/stream"):
                chunked = self.path == "/stream"
                html = b'<a href="/disconnect">Lost connection</a><br><a href="/manual.pdf">Manual</a><br><a href="/stream.bin">Stream</a>' if chunked else b'<a href="/stream">Stream page</a><br><a href="/manual.pdf">File</a>'
                data = html.ljust(8192)
                time.sleep(2)
                self.send_response(200)
                self.send_header("Content-Type", "text/html")
                if chunked:
                    self.send_header("Transfer-Encoding", "chunked")
                else:
                    self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                for i in range(0, len(data), 512):
                    part = data[i:i + 512]
                    self.wfile.write(b"200\r\n" + part + b"\r\n" if chunked else part)
                    self.wfile.flush()
                    time.sleep(.4)
                if chunked:
                    self.wfile.write(b"0\r\n\r\n")
                return
        if self.path == "/" and os.getenv("AGAVE_SCROLL"):
            self.path = "/scroll"
        if self.path == "/" and os.getenv("AGAVE_QUEUE"):
            self.path = "/queue"
        if self.path in ("/range.bin", "/restart.bin"):
            body = bytes(range(251)) * 64
            offset = 0
            if self.headers.get("Range") and self.path == "/range.bin":
                assert self.headers.get("If-Range") == '"edition-1"'
                offset = int(self.headers["Range"][6:-1])
                assert 0 < offset < len(body)
            self.send_response(206 if offset else 200)
            if offset:
                self.send_header("Content-Range", f"bytes {offset}-{len(body)-1}/{len(body)}")
            self.send_header("ETag", '"edition-1"')
            self.send_header("Content-Length", str(len(body) - offset))
            self.end_headers()
            try:
                for pos in range(offset, len(body), 512):
                    self.wfile.write(body[pos:pos + 512])
                    time.sleep(.65 if not self.headers.get("Range") else .1)
            except (BrokenPipeError, ConnectionResetError):
                pass
            return
        if self.path == "/" and os.getenv("AGAVE_PROGRESS"):
            self.path = "/progress"
        if self.path in ("/manual.pdf", "/stream.bin"):
            chunked = self.path == "/stream.bin"
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            if chunked:
                self.send_header("Transfer-Encoding", "chunked")
            else:
                self.send_header("Content-Length", str(16 * 512))
            self.end_headers()
            block = bytes(range(256)) * 2
            try:
                for _ in range(16):
                    self.wfile.write(b"200\r\n" + block + b"\r\n" if chunked else block)
                    time.sleep(.45)
                if chunked:
                    self.wfile.write(b"0\r\n\r\n")
            except (BrokenPipeError, ConnectionResetError):
                pass  # Cancel
            return
        if self.path in ("/sample.bin", "/broken.bin"):
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            if self.path == "/sample.bin":
                self.send_header("Transfer-Encoding", "chunked")
                self.end_headers()
                self.wfile.write(b"3;id=x\r\na\0b\r\n400\r\n" + bytes(range(256))*4 + b"\r\n0\r\n\r\n")
            else:
                self.send_header("Content-Length", "2048")
                self.end_headers()
                self.wfile.write(b"broken")
            return
        if self.path.startswith("/echo?"):
            self.echo(urlsplit(self.path).query)
            return
        if self.path == "/" and os.getenv("AGAVE_FILES"):
            self.path = "/gallery"
        if self.path == "/":
            if not getattr(self.server, "dropped", False):
                # Exercise one empty GET before returning the long header.
                self.server.dropped = True
                self.close_connection = True
                return
            self.send_response(302)
            # Wikipedia sends more than 8 KiB before the blank line.
            self.send_header("X-Wide", "a" * 9216)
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
        if self.path == "/forms":
            self.send_header("Set-Cookie", "sample=ok; Max-Age=3600; Path=/; HttpOnly")
        self.send_header("Content-Encoding", "gzip")
        if self.path == "/wide":
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            self.wfile.write(f"{len(data):x}\r\n".encode() + data + b"\r\n0\r\n\r\n")
            self.wfile.flush()
            time.sleep(65)  # Longer than the client's idle timeout.
            return
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


if __name__ == "__main__":
    if os.getenv("AGAVE_INLINE"):
        from threading import Thread
        cdn = ThreadingHTTPServer(("127.0.0.1", 8893), Site)
        Thread(target=cdn.serve_forever, daemon=True).start()
    ThreadingHTTPServer(("127.0.0.1", 8891), Site).serve_forever()
