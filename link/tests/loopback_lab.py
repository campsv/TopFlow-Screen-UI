#!/usr/bin/env python3
"""分流或代理打开时，家里的设备能不能借 mihomo 连到设备自己的 127.0.0.1（那里不用登录）。
loopback_lab.py LINKD MIHOMO [旧版 LINKD]   (root，Linux，iproute2 iptables dnsmasq curl；用真的 mihomo)

攻击的样子：网页的域名解析到 127.0.0.1。手机拿到的是 198.18.x.x，连上去以后由设备上的 mihomo 去连，
在 topflow-linkd 和 zwrt-datad 看来就是设备自己。"""
import json, os, shutil, subprocess, sys, tempfile, time
LINKD, MIHOMO = map(os.path.abspath, sys.argv[1:3]); OLD = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else ''; HERE = os.path.dirname(os.path.abspath(__file__)); LP = 29870
T = tempfile.mkdtemp(prefix='loop-'); bad = 0; NS = ['lo-rt', 'lo-net', 'lo-c1']
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:600], flush=True)
def x(c, ns=None, check=True, t=40):
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=t)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, log='x'): return subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(f'{T}/{log}.log', 'a'), stderr=subprocess.STDOUT)
def clean():
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split():
            try: os.kill(int(pid), 9)
            except ProcessLookupError: pass
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True)
WEB = '''
import http.server, sys
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        n = int(self.headers.get('content-length') or 0); self.rfile.read(n)
        open(sys.argv[3], 'a').write(self.command + ' ' + self.path + '\\n')
        b = sys.argv[4].encode(); self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    do_POST = do_GET
http.server.ThreadingHTTPServer((sys.argv[1], int(sys.argv[2])), H).serve_forever()
'''
clean()
try:
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    x('ip link add wan type veth peer name r0'); x('ip link set wan netns lo-rt'); x('ip link set r0 netns lo-net')
    for c in ('ip addr add 10.50.0.1/24 dev r0', 'ip link set r0 up', 'ip addr add 203.0.113.10/32 dev lo'): x(c, 'lo-net')
    x('ip link add c1 type veth peer name p1'); x('ip link set c1 netns lo-c1'); x('ip link set p1 netns lo-rt')
    for c in ('ip addr add 10.50.0.2/24 dev wan', 'ip link set wan up', 'ip link add br-lan type bridge', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip link set br-lan up', 'ip link set p1 master br-lan', 'ip link set p1 up', 'ip route add default via 10.50.0.1',
              'sysctl -qw net.ipv4.ip_forward=1', 'iptables -P FORWARD DROP', 'iptables -A FORWARD -i br-lan -o wan -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT', 'iptables -t nat -A POSTROUTING -o wan -j MASQUERADE'): x(c, 'lo-rt')
    for c in ('ip addr add 192.168.0.101/24 dev c1', 'ip link set c1 up', 'ip route add default via 192.168.0.1'): x(c, 'lo-c1')
    open(T + '/web.py', 'w').write(WEB)
    bg([sys.executable, T + '/web.py', '203.0.113.10', '80', T + '/web.hits', 'outside'], 'lo-net')
    bg([sys.executable, T + '/web.py', '127.0.0.1', '9460', T + '/datad.hits', 'inside'], 'lo-rt')          # zwrt-datad: 127.0.0.1 上不用登录
    x('ip link add V3E2net0 type veth peer name m0', 'lo-rt'); x('ip link set m0 netns lo-net', 'lo-rt'); x('ip addr add 192.168.57.2/24 dev V3E2net0', 'lo-rt'); x('ip link set V3E2net0 up', 'lo-rt'); x('ip addr add 192.168.57.1/24 dev m0', 'lo-net'); x('ip link set m0 up', 'lo-net')
    bg([sys.executable, T + '/web.py', '192.168.57.1', '80', T + '/module.hits', 'module'], 'lo-net'); bg([sys.executable, T + '/web.py', '192.168.0.101', '8080', T + '/nas.hits', 'nas'], 'lo-c1')
    bg(['dnsmasq', '-k', '-C', '/dev/null', '-h', '-R', '-u', 'root', '--pid-file=', '--address=/good.test/203.0.113.10', '--address=/evil.test/127.0.0.1', '--address=/zero.test/0.0.0.0', '--address=/own.test/192.168.0.1', '--address=/far.test/127.9.9.9', '--address=/module.test/192.168.57.1', '--address=/home.test/192.168.0.101', '--listen-address=203.0.113.10', '--bind-interfaces'], 'lo-net', log='dns')
    H = T + '/home'; os.makedirs(H + '/proxy/rules'); shutil.copy(MIHOMO, H + '/proxy/mihomo')
    for f in os.listdir(f'{HERE}/../../pack/topflow_ui/proxy/rules'): shutil.copy(f'{HERE}/../../pack/topflow_ui/proxy/rules/{f}', H + '/proxy/rules')
    ENV = dict(LINK_HOME=H, LINK_DIR=T, LINK_QMI_DIR=T, LINK_PORT=str(LP), LINK_DATAD='1', LINK_DATAD_LAN='1', LINK_QUICK='1', PROXY_PROBE='http://good.test/204', PROXY_NS='203.0.113.10', FAKE_5G='wan', LINK_BLOCK_ADS='file:///dev/null', LINK_BLOCK_BAD='file:///dev/null'); link = bg([OLD or LINKD], 'lo-rt', ENV, 'linkd'); time.sleep(2)
    def req(url, body=None, ns='lo-c1', h=(), t=6):
        c = ['curl', '-s', '-m', str(t), '--noproxy', '*', url] + sum((['-H', i] for i in h), []) + (['-X', 'POST', '-d', body] if body is not None else [])
        return x(c, ns, check=False)
    L = f'http://127.0.0.1:{LP}'
    ok('服务在运行', 'topflow-linkd' in req(L + '/version', ns='lo-rt'))
    ok('局域网直接访问要登录', '重新登录' in req(f'http://192.168.0.1:{LP}/version'))
    print('打开分流：', req(L + '/proxy/rp/on', '{"on":true}', ns='lo-rt', t=60)[:120]); e = time.time() + 60
    while time.time() < e and json.loads(req(L + '/proxy/rp', ns='lo-rt') or '{}').get('state') != 'on': time.sleep(.5)
    s = json.loads(req(L + '/proxy/rp', ns='lo-rt')); ok('分流在运行', s['state'] == 'on', [s['state'], s.get('error')])
    for _ in range(20):
        if req('http://good.test/') == 'outside': break
        time.sleep(.5)
    ok('手机经分流能上网', req('http://good.test/') == 'outside', req('http://good.test/'))
    if OLD:         # 升级：服务换成新的，旧服务启动的 mihomo 还在运行，不在自己的组里
        pid = open(H + '/proxy/mihomo.pid').read().strip(); link.kill(); link.wait(); link = bg([LINKD], 'lo-rt', ENV, 'linkd'); time.sleep(2); e = time.time() + 40
        while time.time() < e and (json.loads(req(L + '/proxy/rp', ns='lo-rt') or '{}').get('state') != 'on' or req('http://good.test/') != 'outside'): time.sleep(.5)
        ok('升级后 mihomo 换成新启动的', open(H + '/proxy/mihomo.pid').read().strip() not in (pid, '0', ''), pid)
    for n in ('evil.test', 'zero.test', 'far.test'):
        r = req(f'http://{n}:{LP}/version'); ok(f'{n}：借不到 topflow-linkd', 'topflow-linkd' not in r, r)
        r = req(f'http://{n}:{LP}/version', h=('Host: 127.0.0.1',)); ok(f'{n}：伪造 Host 也不行', 'topflow-linkd' not in r, r)
        r = req(f'http://{n}:9460/state'); ok(f'{n}：借不到 zwrt-datad', r != 'inside', r)
    r = req('http://module.test/goform/x'); ok('借不到 4G 模块的网页', r != 'module', r)
    r = req('http://home.test:8080/'); ok('家里别的设备的域名照常', r == 'nas', r)
    r = req(f'http://evil.test:{LP}/care/ghost', '{}'); ok('也不能替人改设置', '重新登录' in r or not r, r)
    r = req(f'http://own.test:{LP}/version'); ok('解析到设备局域网地址的域名要登录', 'topflow-linkd' not in r, r)
    r = req(L + '/version', ns='lo-rt', h=('Host: evil.test',)); ok('本机来的、但写着别的域名：当作外人', 'topflow-linkd' not in r, r)
    ok('设备自己的程序照常不用登录', 'topflow-linkd' in req(L + '/version', ns='lo-rt') and 'topflow-linkd' in x(['curl', '-s', '--noproxy', '*', f'http://localhost:{LP}/version'], 'lo-rt', check=False))
    j = '{"password":"x"}'; r = req(f'http://a.b.com:{LP}/admin/login', j, h=('Host: rebind.example.com',)) or req(f'http://192.168.0.1:{LP}/admin/login', j, h=('Host: rebind.example.com',)); ok('别人的域名不能试密码', '设备地址' in r, r)
    for h in ('192.168.0.1', '100.101.102.103', 'topflow.tail1234.ts.net', 'topflow'): r = req(f'http://192.168.0.1:{LP}/admin/login', j, h=(f'Host: {h}:9470',)); ok(f'用 {h} 照常能登录', 'zwrt-datad' in r, r)
    hang = subprocess.Popen(['ip', 'netns', 'exec', 'lo-c1', sys.executable, '-c', f'import socket,time\nk=[socket.create_connection(("192.168.0.1",{LP})) for _ in range(40)]\nfor i in range(25):\n  for c in k:\n    try: c.send(b"G")\n    except OSError: pass\n  time.sleep(1)']); time.sleep(2)
    ok('家里有设备占着连接不放：屏幕照常', 'topflow-linkd' in req(L + '/version', ns='lo-rt')); time.sleep(17); r = req(f'http://192.168.0.1:{LP}/version'); ok('占着的连接到时断开，别的设备照常', '重新登录' in r, r); hang.kill()
    x(['curl', '-s', '--noproxy', '*', '-d', '{"on":true}', L + '/care/block'], 'lo-rt'); e = time.time() + 20      # 广告拦截和分流一起开
    knock = lambda: subprocess.run(['ip', 'netns', 'exec', 'lo-c1', sys.executable, '-c', "import socket\ns=socket.socket(); s.settimeout(3)\ntry: s.connect(('203.107.1.1',80)); print('open')\nexcept ConnectionRefusedError: print('refused')\nexcept OSError: print('lost')"], capture_output=True, text=True).stdout.strip()
    while time.time() < e and knock() != 'refused': time.sleep(.5)
    ok('分流开着时，App 的 HTTP DNS 也立刻被拒绝，不进 mihomo', knock() == 'refused', [knock(), json.loads(req(L + '/care', ns='lo-rt'))['block'].get('error')])
    ok('分流照常', req('http://good.test/') == 'outside' and json.loads(req(L + '/proxy/rp', ns='lo-rt'))['state'] == 'on')
    if '-v' in sys.argv: print(x('iptables -S', 'lo-rt'), open(H + '/proxy/config.yaml').read()[-1500:])
finally:
    clean()
    if bad: print('日志在', T)
    else: shutil.rmtree(T, ignore_errors=True)
print('失败', bad); sys.exit(bool(bad))
