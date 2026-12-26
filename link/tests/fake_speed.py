#!/usr/bin/env python3
"""A stand-in for speed.cloudflare.com with a fixed speed.   fake_speed.py PORT DOWN_MBPS UP_MBPS"""
import http.server, json, sys, threading, time, urllib.parse
PORT, DOWN, UP = int(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3]); S = {"code": 0, "heads": [], "up": 0}; M = threading.Lock()
class Rate:
    def __init__(self, mbps): self.r, self.at = mbps * 1e6 / 8, time.monotonic()
    def take(self, n):
        with M: self.at = max(self.at, time.monotonic() - .05) + n / self.r; w = self.at - time.monotonic()
        if w > 0: time.sleep(w)
down, up = Rate(DOWN), Rate(UP); Z = bytes(16384)
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def out(self, code, b): self.send_response(code); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path.startswith('/test/'): S.update(json.loads(urllib.parse.unquote(self.path[6:]))); return self.out(200, json.dumps(S).encode())
        if S["code"]: return self.out(S["code"], b'no')
        if self.path == '/cdn-cgi/trace': return self.out(200, b'fl=1\nh=speed\nip=192.0.2.7\nts=1\nvisit_scheme=https\ncolo=HKG\nsliver=none\nloc=HK\ntls=TLSv1.3\n')
        n = int(self.path.split('bytes=')[1]); self.send_response(200); self.send_header('content-length', str(n)); self.end_headers()
        try:
            while n > 0: down.take(len(Z)); self.wfile.write(Z[:n]); n -= len(Z)
        except OSError: self.close_connection = True
    def do_POST(self):
        with M: S["heads"].append({k.lower(): v for k, v in self.headers.items()})
        n = int(self.headers.get('content-length') or -1); got = 0
        while got < n:
            b = self.rfile.read(min(16384, n - got))
            if not b: self.close_connection = True; return
            got += len(b); S["up"] += len(b); up.take(len(b))
        self.out(200, b'ok')
class T(http.server.ThreadingHTTPServer): daemon_threads = True; request_queue_size = 64
T(('127.0.0.1', PORT), H).serve_forever()
