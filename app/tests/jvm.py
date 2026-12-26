#!/usr/bin/env python3
"""Draws test pictures and runs JvmTest.   jvm.py CLASSES_DIR"""
import http.server, os, shutil, subprocess, sys, tempfile, threading, time
import numpy as np, qrcode
from PIL import Image, ImageFilter
C = sys.argv[1]; HERE = os.path.dirname(os.path.abspath(__file__)); d = tempfile.mkdtemp(); T = 'LPA:1$rsp.example.com$ABCD-1234-EFGH-5678'
q = qrcode.QRCode(border=4, box_size=10); q.add_data(T); q.make(); im = q.make_image().convert('L'); rng = np.random.default_rng(1)
def put(n, i): i.convert('RGB').save(f'{d}/{n}.png')
put('plain', im); put('dark', Image.eval(im, lambda v: 255 - v)); put('tilted', im.rotate(17, expand=True, fillcolor=255, resample=3)); put('upside', im.rotate(180))
big = Image.new('L', (1080, 2340), 245); big.paste(im.resize((520, 520)), (280, 900)); put('screenshot', big); night = Image.new('L', (1080, 2340), 18); night.paste(im.resize((600, 600)), (240, 700)); put('night', night)
small = Image.new('L', (1080, 1920), 255); small.paste(im.resize((150, 150), 3), (60, 1500)); put('small', small)
def cam(size, ang, blur, noise, light):
    c = Image.new('L', (1280, 720), 130); c.paste(im.resize((size, size), 3).rotate(ang, expand=True, fillcolor=200, resample=3), (360, 90)); c = c.filter(ImageFilter.GaussianBlur(blur)); a = np.asarray(c, float); a = a * np.linspace(light, 1, 1280)[None, :] + rng.normal(0, noise, a.shape); return Image.fromarray(a.clip(0, 255).astype('uint8'))
put('cam1', cam(480, 0, 1, 6, 1)); put('cam2', cam(400, 25, 1.5, 12, .5)); put('cam3', cam(300, 8, 1, 8, .4))
w = cam(460, 0, 1, 5, .8); put('cam-slant', w.transform((1280, 720), Image.PERSPECTIVE, (1, .12, -40, .03, 1, -20, .00006, .00018), 3, fillcolor=130))
put('none', Image.fromarray(rng.integers(0, 255, (700, 700), 'uint8'))); put('none-cam', cam(1, 0, 1, 20, .5))
big = im.resize((3000, 3000)).filter(ImageFilter.GaussianBlur(9)); put('huge', big)
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def go(self):
        b = self.rfile.read(int(self.headers.get('content-length', 0))); p = self.path
        if p == '/slow': time.sleep(3)
        if p == '/cut': self.connection.close(); return
        o = b'ok' if p != '/echo' else (self.headers['authorization'] + '|').encode() + b
        self.send_response({'/401': 401, '/302': 302}.get(p, 200))
        if p == '/401': self.send_header('www-authenticate', 'Bearer')
        if p == '/302': self.send_header('location', 'http://example.com/')
        self.send_header('content-length', str(len(o))); self.end_headers(); self.wfile.write(o)
    do_GET = do_POST = go
s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); s.handle_error = lambda *a: None; threading.Thread(target=s.serve_forever, daemon=True).start()
env = {k: v for k, v in os.environ.items() if k not in ('JAVA_TOOL_OPTIONS', '_JAVA_OPTIONS')}; o = d + '/o'; os.makedirs(o); cp = f'{C}:/usr/share/java/json-android.jar:/usr/lib/android-sdk/platforms/android-23/android.jar'
subprocess.run(['javac', '-nowarn', '-encoding', 'UTF-8', '-cp', cp, '-d', o, HERE + '/JvmTest.java'], check=True, env=env, stderr=subprocess.DEVNULL)
rc = subprocess.run(['java', '-Djava.awt.headless=true', '-cp', f'{o}:{cp}', 'me.topflow.manager.JvmTest', d, str(s.server_address[1])], env=env).returncode; shutil.rmtree(d); sys.exit(rc)
