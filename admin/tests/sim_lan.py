#!/usr/bin/env python3
"""zwrt-datad as a caller at home sees it (port 9461): a login, a token, and behind it sim_datad.py.  sim_lan.py PORT DATAD_PORT"""
import base64, http.server, json, sys, urllib.error, urllib.request
PORT, BACK = int(sys.argv[1]), int(sys.argv[2]); PW, TOKEN = 'web-pass-1', 'test-token-123'
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def reply(self, code, b):
        self.send_response(code); self.send_header('content-type', 'application/json'); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b); self.close_connection = True
    def go(self):
        n = int(self.headers.get('content-length', 0)); body = self.rfile.read(n) if n else None; auth = self.headers.get('authorization', '')
        if self.path == '/auth/login':
            if auth != 'Basic ' + base64.b64encode(('admin:' + PW).encode()).decode(): return self.reply(401, b'{"ok":false}')
            return self.reply(200, json.dumps({'ok': True, 'access_token': TOKEN, 'expires_in': 43200}).encode())
        if auth != 'Bearer ' + TOKEN: return self.reply(401, b'{}')
        if self.path == '/version': return self.reply(200, b'{"version":"0.10.79"}')
        try:
            with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{BACK}{self.path}', body if self.command == 'POST' else None, {'authorization': auth}), timeout=30) as r: self.reply(r.status, r.read())
        except urllib.error.HTTPError as e: self.reply(e.code, e.read())
    do_GET = do_POST = go
http.server.ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
