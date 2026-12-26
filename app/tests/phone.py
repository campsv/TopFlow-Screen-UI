"""The app's pages in Chromium, with a phone and a device that are played by this file.
The device is prog/tests/ui/sim_datad.py (datad), link/ topflow-linkd and link/tests/sim_card.py (card, operator)."""
import base64, json, os, shutil, subprocess, sys, threading, time, urllib.error, urllib.parse, urllib.request
GIB = 2 ** 30
from playwright.sync_api import sync_playwright
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DP, LP, CP = 29563, 29564, 29565
PASSWORD, TOKEN = 'web-pass-1', 'test-token-123'
import re; VERSION = re.search(r'versionName="([^"]+)"', open(ROOT + '/app/AndroidManifest.xml').read())[1]


# 这些在哪一页。tap 时当前页上没有，就像人一样从底栏一路点过去
WAY = {k: v.split() for v, l in {'tab:net': 'go:sim go:mobile go:mode go:multi go:data go:find go:speed go:check', 'tab:net go:mobile': 'data roam guard go:nets go:apn', 'tab:net go:mode': 'go:tune go:cells', 'tab:net go:multi': 'agg stfo stsub:4G1 stsub:4G2', 'tab:net go:data': 'go:usage go:strank go:stexp', 'tab:net go:check': 'go:stq go:stcells go:stnbr go:nat',
       'tab:net go:speed': 'go:stsp', 'tab:more': 'go:look go:split go:proxy go:cool go:power go:auto go:care go:block go:backup go:remote go:about web reboot poweroff logout', 'tab:more go:look': 'theme:0 theme:1 theme:2 theme:3 look:glass look:flat'}.items() for k in l.split()}


class Phone:
    def __init__(self, run, www, linkd, w=384, h=800, saved=None, old=False):
        if saved is None and os.environ.get('LOOK'): saved = dict(zip(('theme', 'look'), os.environ['LOOK'].split()))      # LOOK="1 flat"：换个颜色和风格看
        self.over = {}; self.ver = VERSION; self.at, self.far, self.vpn, self.hosts = 'home', '100.101.102.103', True, []      # 在家、在外面、在别人的无线局域网里
        shutil.rmtree(run, ignore_errors=True); os.makedirs(run + '/card'); self.run, self.log = run, run + '/calls.log'
        self.procs = [subprocess.Popen([sys.executable, ROOT + '/prog/tests/ui/sim_datad.py', str(DP), self.log, ROOT + '/prog/tests/ui/sample_state_mu5252.json']), subprocess.Popen([sys.executable, ROOT + '/link/tests/sim_card.py', run + '/card', str(CP)])]
        env = dict(os.environ, LINK_PORT=str(LP), LINK_DATAD=str(CP), LINK_QMI_DIR=run + '/card', LINK_CURL=os.environ.get('SIM_CURL') or ROOT + '/link/tests/fake_curl.py', LINK_DIR=run + '/card', LINK_ADB=ROOT + '/link/tests/fake_adb.py', LINK_QUICK='4', LINK_HOME=run, LINK_MWAN3=run + '/mwan3', LINK_SPEED_URL='http://127.0.0.1:29468')
        open(run + '/mwan3', 'w').write(f'#!/bin/sh\nsleep 0.2\ncurl -s --noproxy "*" http://127.0.0.1:{CP}/mwan3\n'); os.chmod(run + '/mwan3', 0o755)
        for f in (self.test, self.card):
            for _ in range(60):
                try: f({}); break
                except OSError: time.sleep(.1)
        if not old: self.procs.append(subprocess.Popen([linkd], env=env))
        self.saved, self.token, self.down, self.drop, self.asked, self.sent = saved or {}, TOKEN, False, None, [], []
        self.pw = sync_playwright().start(); self.browser = self.pw.chromium.launch(); self.page = self.browser.new_page(viewport={'width': w, 'height': h}, device_scale_factor=2, has_touch=True, is_mobile=True, locale='zh-CN')
        self.errors = []; self.page.on('pageerror', lambda e: self.errors.append(str(e))); self.page.on('console', lambda m: self.errors.append(m.text) if m.type == 'error' and 'Content Security' in m.text else None)
        self.page.expose_function('pyHost', self.host)
        self.page.add_init_script("window.Host={call(id,name,args){pyHost(name,args).then(r=>hostReply(id,r))}};")
        def serve(r):
            n = r.request.url.split('topflow.invalid/')[-1]; f = www + '/' + n
            r.fulfill(body=open(f, 'rb').read(), content_type={'html': 'text/html', 'css': 'text/css', 'js': 'application/javascript'}[n.split('.')[-1]]) if os.path.exists(f) else r.fulfill(status=404)
        self.page.route('**/*', serve); self.page.goto('https://topflow.invalid/index.html')
    def url(self, port, path, body=None, headers=None, t=40): return urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', body, headers or {}), timeout=t)
    def test(self, o): return json.load(self.url(DP, '/test/' + urllib.parse.quote(json.dumps(o))))
    def dev(self, **o): return json.load(self.url(CP, '/dev/' + urllib.parse.quote(json.dumps(o))))
    def card(self, o): return json.load(self.url(CP, '/test/' + urllib.parse.quote(json.dumps(o))))
    def esim(self): return json.load(self.url(LP, '/esim'))
    def lnk(self): return json.load(self.url(LP, '/dev'))
    def host(self, name, args):
        a = json.loads(args)
        if name == 'http': return json.dumps(self.http(a))
        if name == 'save': self.saved[a['k']] = a['v']; return '{}'
        if name == 'load': return json.dumps({'v': self.saved.get(a['k'], '')})
        if name == 'net': return json.dumps({'ip': '192.168.0.101', 'gateway': '192.168.0.1'})
        if name == 'start': return json.dumps({'version': self.ver, 'ip': self.saved.get('ip', ''), 'gateway': '192.168.0.1', 'token': self.saved.get('token', ''), 'theme': self.saved.get('theme', ''), 'text': '', 'from': '', 'test': {'settle': 300, 'again': 200, 'poll': 400}})
        if name == 'qr':
            import qrcode; q = qrcode.QRCode(border=0); q.add_data(a['text']); q.make(); m = q.get_matrix(); self.qr = a['text']
            return json.dumps({'size': len(m), 'bits': ''.join('1' if x else '0' for r in m for x in r)})
        self.asked.append([name, a]); return '{}'
    def http(self, a):
        u = urllib.parse.urlparse(a['url']); out = lambda s, b='', sent=True: {'status': s, 'sent': sent, 'body': b}
        self.hosts.append((u.hostname, u.path, bool(a['token'] or a['basic'])))
        if self.at == 'cafe' and u.hostname == '192.168.0.1': return out(404, '<html>别人的路由器</html>')
        if self.down or u.hostname != {'home': '192.168.0.1', 'out': self.far, 'cafe': self.far if self.vpn else ''}[self.at]: return out(-1, sent=False)
        if u.path == '/remote/hello': return self.forward(u, None)
        if u.path == '/auth/login':
            if a['basic'] != 'admin:' + PASSWORD: return out(401, '{"ok":false}')
            return out(200, json.dumps({'ok': True, 'access_token': self.token, 'expires_in': 43200}))
        if a['token'] != self.token: return out(401, '{}')
        body = a['body'].encode() if a['method'] == 'POST' else None
        if body: self.sent.append([u.path, json.loads(body)])
        if self.drop and body and self.drop in a['body']: self.drop = None; threading.Timer(1.2, lambda: setattr(self, 'down', False)).start(); self.forward(u, body); self.down = True; return out(-1)     # 收到了，但无线局域网断在回答之前
        return self.forward(u, body)
    def forward(self, u, body):
        if u.path in self.over and not body: return {'status': 200, 'sent': True, 'body': json.dumps(self.over[u.path])}      # 换掉一个回答，给没法模拟的情形用
        try:
            with self.url({9461: DP, 9470: LP}[u.port], u.path + ('?' + u.query if u.query else ''), body, {'authorization': 'Bearer ' + TOKEN}) as r: return {'status': r.status, 'sent': True, 'body': r.read().decode()}
        except urllib.error.HTTPError as e: return {'status': e.code, 'sent': True, 'body': e.read().decode()}
        except OSError: return {'status': -1, 'sent': False, 'body': ''}
    # —— 像手指一样用
    def tap(self, a, n=0):
        at = self.page.locator(f'[data-a="{a}"]')
        if a == 'back' and not at.count(): return      # 已经在底栏那一层
        if a in WAY and not at.count():
            self.page.wait_for_timeout(500)
            if not at.count(): [self.tap(x) for x in WAY[a]]
        self.page.locator(f'[data-a="{a}"]').nth(n).tap(timeout=8000); self.page.wait_for_timeout(120)
    def has(self, sel, t=8000):
        try: self.page.locator(sel).first.wait_for(state='visible', timeout=t); return True
        except Exception: return False
    def gone(self, sel, t=8000):
        try: self.page.locator(sel).first.wait_for(state='detached', timeout=t); return True
        except Exception: return False
    def says(self, text, t=12000):
        try: self.page.wait_for_function('t=>document.querySelector("#toast.on")?.textContent.includes(t)', arg=text, timeout=t); return True
        except Exception: return False
    def toast(self): return self.page.locator('#toast').text_content()
    def yes(self): self.page.locator('.sheet button[type=submit]').tap(); self.page.wait_for_timeout(120)
    def no(self): self.page.locator('.sheet .btn').last.tap(); self.page.wait_for_timeout(120)
    def fill(self, k, v): self.page.locator(f'.sheet [data-f="{k}"]').fill(v)
    def until(self, f, t=15):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            self.page.wait_for_timeout(80)
        return False
    def text(self): return self.page.locator('#view').inner_text()
    def shot(self, n): os.makedirs(self.run + '/out', exist_ok=True); self.page.wait_for_timeout(260); self.page.screenshot(path=f'{self.run}/out/{n}.png')
    def login(self, then='.hcs'): self.page.fill('[name=pw]', PASSWORD); self.page.tap('#login [type=submit]'); assert self.has(then), self.text()
    def last(self, action): c = [b['params'] for p, b in self.sent if p == '/control' and b['action'] == action]; return c[-1] if c else None
    def close(self):
        self.browser.close(); self.pw.stop()
        for p in self.procs: p.terminate()
        for p in self.procs: p.wait()
