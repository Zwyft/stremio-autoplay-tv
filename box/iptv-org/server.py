#!/usr/bin/env python3
"""Serve the cached iptv-org playlist and US guide on port 8098.

Routes:
  /playlist.m3u             the cached, alive, English playlist (US first)
  /guide/us.xml.gz          the cached US TV guide (the main one)
  /guide/us-extra.xml.gz    the second US guide (iptv-epg.org; fills the channels the main guide lacks)
  /status.json              last update facts
  /                   the same facts as JSON
"""
import json
import mimetypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
CUR = HERE / "current"
PORT = 8098


class Handler(BaseHTTPRequestHandler):
    server_version = "iptv-org-cache/1.0"

    def log_message(self, fmt, *args):
        pass

    def send_file(self, path, ctype):
        try:
            data = path.read_bytes()
        except FileNotFoundError:
            self.send_error(404, "not ready")
            return
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        try:
            self.wfile.write(data)
        except Exception:
            pass

    def do_GET(self):
        p = self.path.split("?", 1)[0]
        if p in ("/", "/status.json"):
            self.send_file(HERE / "status.json", "application/json")
        elif p in ("/playlist.m3u", "/iptv.m3u", "/playlist"):
            self.send_file(CUR / "playlist.m3u", "audio/x-mpegurl; charset=utf-8")
        elif p in ("/guide/us.xml.gz", "/us-guide.xml.gz"):
            self.send_file(CUR / "us-guide.xml.gz", "application/gzip")
        elif p in ("/guide/us-extra.xml.gz", "/us-guide-extra.xml.gz"):
            self.send_file(CUR / "us-guide-extra.xml.gz", "application/gzip")
        elif p == "/health":
            ok = (CUR / "playlist.m3u").exists()
            self.send_response(200 if ok else 503)
            self.send_header("Content-Type", "text/plain")
            self.end_headers()
            self.wfile.write(b"ok\n" if ok else b"not ready\n")
        else:
            self.send_error(404, "not found")


def main():
    srv = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print("iptv-org cache serving %s on http://0.0.0.0:%d" % (CUR, PORT), flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
