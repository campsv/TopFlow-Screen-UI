"""The iPhone pages in WebKit (Safari's engine, here the Linux build), with the stand-in device.   webkit.py RUNDIR APPDIR LINKD
Needs webkit2gtk-driver and xvfb. Looks at the layout and that the script runs; the taps are tested in app/tests/app_flows.py."""
import base64, http.server, json, os, subprocess, sys, threading, time, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)) + '/../../app/tests')
import phone; phone.DP, phone.LP, phone.CP = 29663, 29664, 29665
run, app, linkd = sys.argv[1:4]; bad = 0
p = phone.Phone(run, app, linkd)
page = open(app + '/index.html', encoding='utf-8').read()
import re
page = re.sub(r'<meta http-equiv="Content-Security-Policy"[^>]*>', '<script>window.errs=[];onerror=(m,f,l)=>errs.push(m+" "+l);onunhandledrejection=e=>errs.push(String(e.reason));window.Host={call(i,n,a){fetch("/host",{method:"POST",body:JSON.stringify([n,a])}).then(r=>r.text()).then(t=>hostReply(i,t))}}</script>', page)
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, b, t): self.send_response(200); self.send_header('content-type', t); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self): self.out(page.encode() if self.path == '/' else b'', 'text/html; charset=utf-8')
    def do_POST(self):
        n, a = json.loads(self.rfile.read(int(self.headers['content-length']))); r = p.host(n, a)
        if n == 'start': r = json.dumps({**json.loads(r), 'os': 'ios'})
        self.out((r or '{}').encode(), 'application/json')
srv = http.server.ThreadingHTTPServer(('127.0.0.1', 29670), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
x = subprocess.Popen(['Xvfb', ':77', '-screen', '0', '500x1000x24'], stderr=subprocess.DEVNULL); env = dict(os.environ, DISPLAY=':77', WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS='1', LIBGL_ALWAYS_SOFTWARE='1', WEBKIT_DISABLE_DMABUF_RENDERER='1', WEBKIT_DISABLE_COMPOSITING_MODE='1'); env.pop('http_proxy', 0); env.pop('HTTP_PROXY', 0)
d = subprocess.Popen(['dbus-run-session', 'WebKitWebDriver', '--port=29671'], env=env, stderr=subprocess.DEVNULL); time.sleep(1.5)
op = urllib.request.build_opener(urllib.request.ProxyHandler({}))
def w(m, path, o=None): return json.load(op.open(urllib.request.Request('http://127.0.0.1:29671' + path, None if m != 'POST' else json.dumps(o or {}).encode(), {'content-type': 'application/json'}, method=m), timeout=60))['value']
def ok(name, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(e)[:600], flush=True)
try:
    s = '/session/' + w('POST', '/session', {'capabilities': {'alwaysMatch': {'webkitgtk:browserOptions': {'binary': '/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/MiniBrowser', 'args': ['--automation', '--fullscreen']}}}})['sessionId']
    js = lambda c: w('POST', s + '/execute/sync', {'script': c, 'args': []})
    def shot(n): open(f'{run}/{n}.png', 'wb').write(base64.b64decode(w('GET', s + '/screenshot')))
    try: w('POST', s + '/window/rect', {'x': 0, 'y': 0, 'width': 390, 'height': 800})
    except Exception as e: print('窗口大小', e)
    w('POST', s + '/url', {'url': 'http://127.0.0.1:29670/'}); time.sleep(2)
    ok('登录页', js("return !!document.querySelector('#login')"), js('return errs')); shot('wk-login'); print(js('return [innerWidth,innerHeight,navigator.userAgent]'))
    js("document.querySelector('[name=ip]').value='192.168.0.1';document.querySelector('[name=pw]').value='%s';document.querySelector('#login [type=submit]').click()" % phone.PASSWORD); time.sleep(4)
    ok('登录后有读数', '下载' in js('return document.body.innerText') or js("return !!document.querySelector('.hero')"), js('return [errs,document.body.innerText.slice(0,300)]')); shot('wk-home')
    for t in ('net', 'sim', 'wifi', 'more'):
        js(f"document.querySelector('[data-a=\"tab:{t}\"]').click()"); time.sleep(2.5); shot('wk-' + t)
        ok('不会左右滚动 ' + t, js('return Math.max(document.documentElement.scrollWidth,document.querySelector("#view").scrollWidth)<=innerWidth'), js('return [document.documentElement.scrollWidth,innerWidth]'))
    js("document.querySelector('[data-a=\"tab:sim\"]').click()"); time.sleep(1); js("document.querySelector('[data-a=\"code\"]')?.click()"); time.sleep(.8); shot('wk-sheet'); ok('弹出层', js("return !!document.querySelector('.sheet')"))
    ok('没有脚本错误', not js('return errs'), js('return errs'))
finally:
    d.terminate(); x.terminate(); srv.shutdown(); p.close()
print('失败', bad); sys.exit(bool(bad))
