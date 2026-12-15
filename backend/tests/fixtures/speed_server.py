#!/usr/bin/env python3
"""Local stand-in for the speed test server, so tests use no internet data.

Usage: speed_server.py <port> <mode>
  normal    sends and receives at about 4 MB/s
  noupload  answers uploads with HTTP 429
  slowup    reads uploads far too slowly to finish in time
  picky     refuses downloads over 10 MB with HTTP 403, as the real server does for some sizes
"""
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

MODE = sys.argv[2]
CHUNK = 40_000


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def reply(self, code, length=0):
        self.send_response(code)
        self.send_header("Content-Length", str(length))
        self.send_header("CF-RAY", "0123456789abcdef-TST")
        self.end_headers()

    def do_GET(self):
        n = int(parse_qs(urlparse(self.path).query)["bytes"][0])
        if MODE == "picky" and n > 10_000_000:
            return self.reply(403)
        self.reply(200, n)
        while n > 0:
            self.wfile.write(bytes(min(CHUNK, n)))
            n -= CHUNK
            time.sleep(0.01)

    def do_POST(self):
        left = int(self.headers["Content-Length"])
        if MODE == "noupload":
            self.close_connection = True
            return self.reply(429)
        small = left <= 250_000  # the probe always passes
        while left > 0:
            left -= len(self.rfile.read(min(CHUNK, left)))
            time.sleep(1 if MODE == "slowup" and not small else 0.01)
        self.reply(200)


try:
    ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
except (KeyboardInterrupt, BrokenPipeError):
    pass
