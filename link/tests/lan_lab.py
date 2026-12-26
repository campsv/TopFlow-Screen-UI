#!/usr/bin/env python3
"""One device out by one card, and speed limits, on a network of its own: real routing, real iptables, real tc.
lan_lab.py LINKD [MIHOMO]   (root, Linux with namespaces, iproute2, iptables, tc)
The router has two ways out, like the 5G and 4G1 cards; the web site answers with the address it sees."""
import json, os, shutil, subprocess, sys, tempfile, time
LINKD = os.path.abspath(sys.argv[1]); MIHOMO = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else ''; LP = 29880; DP = 29881
HERE = os.path.dirname(os.path.abspath(__file__))
T = tempfile.mkdtemp(prefix='lanlab-'); bad = 0; procs = []
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:1500], flush=True)
def x(c, ns=None, check=True, t=60):
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=t)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, log='x'):
    p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(f'{T}/{log}.out', 'a'), stderr=open(f'{T}/{log}.log', 'a')); procs.append(p); return p
NS = ['ll-rt', 'll-net', 'll-c1', 'll-c2']
def clean():
    for p in procs:
        if p.poll() is None: p.terminate()
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split(): os.kill(int(pid), 9) if os.path.exists('/proc/' + pid) else None
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True); shutil.rmtree('/etc/netns/' + n, ignore_errors=True)
clean()
WEB = r'''
import http.server
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path.startswith('/geo/'):
            import os
            p = os.path.dirname(os.path.abspath(__file__)) + self.path
            if not os.path.exists(p): self.send_response(404); self.end_headers(); return
            b = open(p, 'rb').read(); self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b); return
        b = (self.client_address[0] if self.path != '/big' else 'x' * 3000000).encode()
        self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_POST(self):
        n = int(self.headers.get('content-length', 0)); left = n
        while left > 0: left -= len(self.rfile.read(min(65536, left)))
        self.send_response(200); self.send_header('content-length', '2'); self.end_headers(); self.wfile.write(b'ok')
http.server.ThreadingHTTPServer(('', 80), H).serve_forever()
'''
try:
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    for i in (0, 1):    # two ways out to the same internet
        x(f'ip link add w{i} type veth peer name n{i}'); x(f'ip link set w{i} netns ll-rt'); x(f'ip link set n{i} netns ll-net')
        x(f'ip addr add 10.6{i}.0.1/24 dev n{i}', 'll-net'); x(f'ip link set n{i} up', 'll-net')
        x(f'ip addr add 10.6{i}.0.2/24 dev w{i}', 'll-rt'); x(f'ip link set w{i} up', 'll-rt')
    x('ip addr add 203.0.113.10/32 dev lo', 'll-net'); x('sysctl -qw net.ipv4.ip_forward=1', 'll-net')
    for c in ('ip link add br-lan type bridge', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip link set br-lan up', 'ip route add default via 10.60.0.1 dev w0',
              'sysctl -qw net.ipv4.ip_forward=1', 'iptables -P FORWARD DROP', 'iptables -A FORWARD -i br-lan -o w0 -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT', 'iptables -t nat -A POSTROUTING -o w0 -j MASQUERADE'): x(c, 'll-rt')
    for i, n in ((1, 'll-c1'), (2, 'll-c2')):
        x(f'ip link add c{i} type veth peer name p{i}'); x(f'ip link set c{i} netns {n}'); x(f'ip link set p{i} netns ll-rt'); x(f'ip link set p{i} master br-lan', 'll-rt'); x(f'ip link set p{i} up', 'll-rt')
        for c in (f'ip link set c{i} address 02:00:00:00:00:0{i}', f'ip addr add 192.168.0.10{i}/24 dev c{i}', f'ip link set c{i} up', 'ip route add default via 192.168.0.1'): x(c, n)
    open(T + '/web.py', 'w').write(WEB); bg([sys.executable, T + '/web.py'], 'll-net', log='web')
    # the fake datad lives inside the router's namespace, where linkd asks
    open(T + '/dd.py', 'w').write('''import json, http.server
UP = {"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": None}
class D(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        b = json.loads(self.rfile.read(int(self.headers.get("content-length", 0))) or b"{}"); r = {}
        if b.get("method") == "status" and b.get("service", "").startswith("network.interface."):
            d = UP.get(b["service"].split(".")[-1]); r = {"up": bool(d), "l3_device": d or ""}
        o = json.dumps({"result": r}).encode(); self.send_response(200); self.send_header("content-length", str(len(o))); self.end_headers(); self.wfile.write(o)
    do_GET = do_POST
http.server.ThreadingHTTPServer(("127.0.0.1", %d), D).serve_forever()
''' % DP)
    bg([sys.executable, T + '/dd.py'], 'll-rt', log='dd')
    H = T + '/home'; os.makedirs(H)
    ENV = dict(LINK_HOME=H, LINK_DIR=T, LINK_QMI_DIR=T, LINK_PORT=str(LP), LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_QUICK='1', LINK_BLOCK_ADS='file://' + T + '/ads.txt', LINK_BLOCK_BAD='file://' + T + '/bad.txt', PROXY_HOSTS='www.youtube.com=203.0.113.10,www.bilibili.com=203.0.113.10,www.steamcontent.com=203.0.113.10,www.baidu.com=203.0.113.10,www.google.com=203.0.113.10,www.newcn.test=203.0.113.10', PROXY_RULES_URL='http://203.0.113.10')
    link = bg([LINKD], 'll-rt', ENV, 'linkd'); time.sleep(2)
    def req(path, body=None):
        c = ['curl', '-s', '-m', '30', '--noproxy', '*', f'http://127.0.0.1:{LP}{path}'] + (['-X', 'POST', '-d', json.dumps(body)] if body is not None else [])
        r = x(c, 'll-rt', check=False)
        try: return json.loads(r)
        except ValueError: return r
    def until(f, t=12):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(.3)
        return bool(f())
    def get(ns='ll-c1', t=6): return x(['curl', '-s', '-m', str(t), '--noproxy', '*', 'http://203.0.113.10/'], ns, check=False, t=30).strip()
    def rate(ns='ll-c1', up=False):
        if up: c = ['sh', '-c', 'head -c 3000000 /dev/zero | curl -s -m 30 --noproxy "*" -o /dev/null -w "%{speed_upload}" --data-binary @- http://203.0.113.10/up']
        else: c = ['curl', '-s', '-m', '30', '--noproxy', '*', '-o', '/dev/null', '-w', '%{speed_download}', 'http://203.0.113.10/big']
        try: return float(x(c, ns, check=False, t=40)) * 8 / 1e6
        except ValueError: return 0
    for _ in range(20):
        if isinstance(req('/lan'), dict): break
        time.sleep(.3)
    for i in (0, 1): x(f'sysctl -qw net.ipv4.conf.w{i}.rp_filter=1', 'll-rt')     # strict, like many routers
    ok('一开始：都从 5G 出去', get() == '10.60.0.2' and get('ll-c2') == '10.60.0.2', [get(), get('ll-c2')])
    x(['ping', '-c1', '-W1', '192.168.0.1'], 'll-c1', check=False); x(['ping', '-c1', '-W1', '192.168.0.1'], 'll-c2', check=False)
    r = req('/lan/line', {'mac': '02:00:00:00:00:01', 'line': 1}); time.sleep(1.5)
    ok('第一台改成从 4G1 出去', get() == '10.61.0.2' and get('ll-c2') == '10.60.0.2', [r, get(), get('ll-c2'), x('ip rule', 'll-rt')])
    ok('选了卡的设备不走 IPv6（IPv6 会从默认卡出去，看起来 IP 乱跳）', '02:00:00:00:00:01' in x('ip6tables -S TFLAN6', 'll-rt', check=False).lower() and '-j TFLAN6' in x('ip6tables -S FORWARD', 'll-rt'), x('ip6tables -S', 'll-rt', check=False))
    s = req('/lan'); ok('状态里写着已生效', s['devices'][0]['line'] == 1 and s['devices'][0]['routed'], s)
    ok('局域网里还能互相访问', '0% packet loss' in x(['ping', '-c1', '-W2', '192.168.0.102'], 'll-c1', check=False))
    r = req('/lan/line', {'mac': '02:00:00:00:00:02', 'line': 2}); time.sleep(1.5); s = req('/lan')
    ok('4G2 没连上：先走默认，页面能看出来', get('ll-c2') == '10.60.0.2' and not [d for d in s['devices'] if d['mac'].endswith('02')][0]['routed'], [get('ll-c2'), s])
    ok('设置存下来了', json.load(open(H + '/lan.json'))['devices'][0]['line'] == 1)
    link.terminate(); link.wait(); link = bg([LINKD], 'll-rt', ENV, 'linkd'); time.sleep(3)
    ok('服务重新启动后接着生效', get() == '10.61.0.2', [get(), x('ip rule', 'll-rt')])
    req('/lan/line', {'mac': '02:00:00:00:00:01', 'line': -1}); req('/lan/line', {'mac': '02:00:00:00:00:02', 'line': -1}); time.sleep(1.5)
    ok('改回默认后完全恢复原样', get() == '10.60.0.2' and ' 84:' not in '\n' + x('ip rule', 'll-rt') and 'TFLAN' not in x('iptables -S', 'll-rt') + x('iptables -t nat -S', 'll-rt') + x('ip6tables -S', 'll-rt'), [get(), x('ip rule', 'll-rt')])
    # limits
    base = rate(); req('/lan/limit', {'mac': '02:00:00:00:00:01', 'down': 5, 'up': 2}); time.sleep(1.5)
    d, u, other = rate(), rate(up=True), rate('ll-c2')
    ok('下载限 5 Mbps', 3.5 < d < 6, [base, d, x('tc -s class show dev br-lan', 'll-rt')]); ok('上传限 2 Mbps', 1 < u < 2.6, u); ok('另一台不受影响', other > 20, other)
    ok('限速的设备不走 IPv6（限速按 IPv4 地址，IPv6 会绕过去）', '02:00:00:00:00:01' in x('ip6tables -S TFLIM6', 'll-rt', check=False).lower() and '-j TFLIM6' in x('ip6tables -S FORWARD', 'll-rt'), x('ip6tables -S', 'll-rt', check=False))
    req('/lan/limit', {'mac': '02:00:00:00:00:01', 'down': 0, 'up': 0}); time.sleep(1.5)
    ok('取消限速后恢复，tc 设置也清掉', rate() > 20 and 'TFLIM' not in x('ip6tables -S', 'll-rt') and 'htb' not in x('tc qdisc show dev br-lan', 'll-rt') and 'ingress' not in x('tc qdisc show dev br-lan', 'll-rt'), x('tc qdisc show dev br-lan', 'll-rt'))
    ok('不认识的设备不收', req('/lan/line', {'mac': 'nope', 'line': 1}).get('ok') is False)
    # 智能分流
    def srcs(ns='ll-c1', n=40): return [get(ns, 4) for _ in range(n)]
    r = req('/lan/balance', {'mode': 1}); time.sleep(2.5); b = req('/lan')['balance']
    ok('智能分流：按质量算出比例', b['on'] and b['weights'][0] > b['weights'][1] > 0 and b['weights'][2] == 0 and sum(b['weights']) == 100, b)
    s4 = srcs(); n4 = s4.count('10.61.0.2')
    ok('按连接分：两张卡都在用，好的卡用得多', 2 <= n4 <= 20 and s4.count('10.60.0.2') + n4 == 40, [n4, b, x('iptables -t mangle -S TFBAL', 'll-rt')])
    req('/stats/failover', {'on': False}); open(T + '/q0', 'w').write('40 75'); time.sleep(2.5); b = req('/lan')['balance']
    ok('5G 丢包严重：不分了，说明原因', not b['on'] and '不足两张' in b['why'] and ' 96:' not in '\n' + x('ip rule', 'll-rt'), b)
    open(T + '/q0', 'w').write('200 0'); req('/lan/balance', {'mode': 2}); time.sleep(2.5); b = req('/lan')['balance']
    ok('分流时整个家里走 IPv4', '-j TFBAL6' in x('ip6tables -S FORWARD', 'll-rt'))
    ok('按设备分：每台固定一张卡', b['on'] and get() == '10.60.0.2' and get('ll-c2') == '10.61.0.2' and len(set(srcs('ll-c2', 8))) == 1, [b, get(), get('ll-c2')])
    os.unlink(T + '/q0'); req('/lan/balance', {'mode': 0}); req('/stats/failover', {'on': True}); time.sleep(1.5)
    ok('关掉分流：规则全清', 'TFBAL' not in x('iptables -t mangle -S', 'll-rt') + x('ip6tables -S', 'll-rt') and ' 96:' not in '\n' + x('ip rule', 'll-rt') and get() == '10.60.0.2', x('iptables -t mangle -S', 'll-rt'))
    # 上网时间
    C1 = '02:00:00:00:00:01'
    r = req('/care/pause', {'mac': C1, 'min': 60}); time.sleep(1)
    ok('暂停上网：这台出不去，别的照常', get(t=3) == '' and get('ll-c2') == '10.60.0.2' and [d for d in r['devices'] if d['mac'] == C1][0]['off'], [get(t=3), r])
    ok('暂停时还能连路由器', '0% packet loss' in x(['ping', '-c1', '-W2', '192.168.0.1'], 'll-c1', check=False))
    r = req('/care/pass', {'mac': C1, 'min': 0}); time.sleep(1); ok('取消暂停马上恢复', get() == '10.60.0.2', get())
    lt = time.localtime(); m = lt.tm_hour * 60 + lt.tm_min
    req('/care/time', {'mac': C1, 'win': [{'on': True, 'from': (m - 1) % 1440, 'to': (m + 60) % 1440, 'days': 127}]}); time.sleep(1)
    r = req('/care'); d = [d for d in r['devices'] if d['mac'] == C1][0]
    ok('断网时段：到点断网，说明原因', get(t=3) == '' and d['off'] and '时间安排' in d['why'], d)
    req('/care/pass', {'mac': C1, 'min': 30}); time.sleep(1); ok('放行 30 分钟', get() == '10.60.0.2')
    req('/care/time', {'mac': C1, 'win': [{'on': False}]}); req('/care/pass', {'mac': C1, 'min': 0}); time.sleep(1)
    ok('规则去掉后完全恢复', get() == '10.60.0.2' and 'TFCARE' not in x('iptables -t mangle -S', 'll-rt'), x('iptables -t mangle -S', 'll-rt'))
    ok('时间不对的不收', req('/care/time', {'mac': C1, 'win': [{'on': True, 'from': 2000, 'to': 1}]}).get('ok') is False)
    # 拦截：设备上自己的 dnsmasq 和原厂的一样在 53 口
    open(T + '/main.conf', 'w').write('port=53\nlisten-address=192.168.0.1\nbind-interfaces\nno-resolv\nno-hosts\naddress=/example.test/203.0.113.10\naddress=/ads.example.test/203.0.113.99\naddress=/doubleclick.net/203.0.113.98\npid-file=' + T + '/main.pid\nuser=root\n')
    bg(['dnsmasq', '-k', '-C', T + '/main.conf'], 'll-rt', log='dnsmain'); time.sleep(1)
    open(T + '/bad.txt', 'w').write('\n'.join(['0.0.0.0 bad%d.example.net' % i for i in range(20)]) + '\n'); open(T + '/ads.txt', 'w').write('\n'.join(['address=/ads.example.test/', 'address=/jpush.cn/', 'address=/umengcloud.com/'] + ['address=/a%d.example.org/' % i for i in range(30)]) + '\n')
    def ask(name, ns='ll-c1'):
        r = x(['dig', '+short', '+time=2', '+tries=1', '@192.168.0.1', name], ns, check=False).strip()
        if r: return r
        return 'NX' if 'NXDOMAIN' in x(['dig', '+time=2', '+tries=1', '@192.168.0.1', name], ns, check=False) else '?'
    ok('打开前：都能解析', ask('doubleclick.net') == '203.0.113.98' and ask('example.test') == '203.0.113.10')
    req('/care/block', {'on': True}); time.sleep(4); c = req('/care')['block']
    ok('打开拦截：服务起来了，规则下载好了', c['running'] and c['rules'] > 30 and c['updated'] > 0, c)
    ok('广告名字被挡，正常名字照常', ask('doubleclick.net') == 'NX' and ask('ads.example.test') == 'NX' and ask('example.test') == '203.0.113.10', [ask('doubleclick.net'), ask('ads.example.test'), ask('example.test')])
    ok('另一台也被保护，恶意网站也挡', ask('ads.example.test', 'll-c2') == 'NX' and ask('bad3.example.net', 'll-c2') == 'NX')
    # App 开屏广告：内置的名单、App 自己的 HTTP DNS、放行
    def knock(ip, ns='ll-c1', port=80):      # 立刻被拒绝，不能让 App 干等
        t = time.time(); r = subprocess.run(['ip', 'netns', 'exec', ns, sys.executable, '-c', f"import socket; s=socket.socket(); s.settimeout(4)\ntry: s.connect(('{ip}',{port})); print('open')\nexcept ConnectionRefusedError: print('refused')\nexcept OSError: print('lost')"], capture_output=True, text=True).stdout.strip()
        return r if time.time() - t < 1.5 else r + ' slow'
    ok('常见广告 SDK 不用下载名单就拦', all(ask(n) == 'NX' for n in ('api-access.pangolin-sdk-toutiao.com', 'sdk.e.qq.com', 'open.e.kuaishou.com', 'httpdns.alicdn.com')))
    ok('App 自己的 HTTP DNS：立刻拒绝', knock('203.107.1.1') == 'refused' and knock('203.107.1.33', port=443) == 'refused' and knock('119.29.29.29') == 'refused' and knock('118.89.204.198') == 'refused', [knock('203.107.1.1'), knock('119.29.29.29')])
    ok('别的网站不受影响', knock('203.0.113.10') == 'open' and get() == '10.60.0.2', knock('203.0.113.10'))
    ok('推送和一键登录不拦', 'jpush' not in open(H + '/block/ads.conf').read() and ask('sdk.jpush.cn') != 'NX', ask('sdk.jpush.cn'))
    ok('最近拦截：有网址和设备', until(lambda: any(r['name'] == 'sdk.e.qq.com' and r['ip'] == '192.168.0.101' for r in req('/care')['block']['recent'])), req('/care')['block'].get('recent'))
    r = req('/care/allow', {'name': 'sdk.e.qq.com', 'on': True}); ok('放行一个：只放它，同一条规则下别的照拦', until(lambda: ask('sdk.e.qq.com') != 'NX' and ask('win.e.qq.com') == 'NX') and ask('x.sdk.e.qq.com') != 'NX' and req('/care')['block']['allow'] == ['sdk.e.qq.com'], (r, req('/care')['block']['allow']))
    r = req('/care/allow', {'name': 'ads.example.test', 'on': True}); ok('放行名单里的', until(lambda: ask('ads.example.test') == '203.0.113.99'), r)
    for n in ('sdk.e.qq.com', 'ads.example.test'): req('/care/allow', {'name': n, 'on': False})
    ok('移除放行后又拦', until(lambda: ask('sdk.e.qq.com') == 'NX' and ask('ads.example.test') == 'NX') and req('/care')['block']['allow'] == [])
    ok('写错的网址不收', all(req('/care/allow', b_).get('ok') is False for b_ in ({'name': 'a b.com', 'on': True}, {'name': 'x/y.com', 'on': True}, {'name': 'com', 'on': True}, {'name': 'a.com'})))
    req('/care/block', {'http': False}); ok('可以关掉这一项', until(lambda: knock('203.107.1.1') != 'refused') and ask('httpdns.alicdn.com') != 'NX', knock('203.107.1.1')); req('/care/block', {'http': True}); until(lambda: knock('203.107.1.1') == 'refused')
    req('/care/blockdev', {'mac': C1, 'on': False}); time.sleep(1.5)
    ok('这台的 HTTP DNS 也不管了', knock('203.107.1.1') != 'refused' and knock('203.107.1.1', 'll-c2') == 'refused')
    ok('单独关掉一台：这台不拦，别的照拦', ask('ads.example.test') == '203.0.113.99' and ask('ads.example.test', 'll-c2') == 'NX')
    time.sleep(1.5); c = req('/care')['block']; ok('数得出今天拦了几次、拦了谁', c['today'] >= 3 and c['top'] and c['top'][0]['name'] in ('ads.example.test', 'doubleclick.net'), c)
    req('/care/block', {'mode': 1}); req('/care/blockdev', {'mac': C1, 'on': True}); time.sleep(1.5)
    ok('只拦选中的设备', knock('203.107.1.1') == 'refused' and knock('203.107.1.1', 'll-c2') != 'refused' and ask('ads.example.test') == 'NX' and ask('ads.example.test', 'll-c2') == '203.0.113.99')
    s = req('/stats/screen?page=block'); ok('屏幕：拦截页', '今天拦截' in s['html'] and len(s['acts']) > 4, s['html'][:300])
    req('/care/block', {'on': False}); time.sleep(1.5)
    ok('关掉拦截：转发规则和服务都清掉', ask('doubleclick.net') == '203.0.113.98' and 'TFDNS' not in x('iptables -t nat -S', 'll-rt') and 'topflow' not in x(['sh', '-c', 'ps -eo args | grep dnsmas[q]'], check=False), x('iptables -t nat -S', 'll-rt'))
    # 备份与恢复
    req('/lan/limit', {'mac': C1, 'down': 7, 'up': 0}); req('/care/time', {'mac': C1, 'quota': 90})
    bk = req('/care/backup'); ok('备份里有设置', 'lan.json' in bk['files'] and 'care.json' in bk['files'] and json.loads(bk['files']['care.json'])['devices'][0]['quota'] == 90, list(bk.get('files', {})))
    r = req('/care/snap', {}); ok('存一份在设备上', not r['backups'][0]['auto'] and len(r['backups']) <= 2, r.get('backups'))
    req('/lan/limit', {'mac': C1, 'down': 0, 'up': 0}); req('/care/time', {'mac': C1, 'quota': 0})
    big = json.dumps({'backup': bk}); open(T + '/bk.json', 'w').write(big)
    r = x(['curl', '-s', '-m', '30', '--noproxy', '*', f'http://127.0.0.1:{LP}/care/restore', '-X', 'POST', '--data-binary', '@' + T + '/bk.json'], 'll-rt', check=False)
    ok('从手机发回来的备份恢复', '"ok":true' in r, r); link.wait(timeout=10)
    link = bg([LINKD], 'll-rt', ENV, 'linkd'); time.sleep(2.5)
    l = req('/lan'); c = req('/care')
    ok('恢复后重新启动，设置回来了', [d for d in l['devices'] if d['mac'] == C1][0]['down'] == 7 and [d for d in c['devices'] if d['mac'] == C1][0]['quota'] == 90, [l, c])
    ok('坏的备份不收', req('/care/restore', {'backup': {'files': {}}}).get('ok') is False and req('/care/restore', {'name': '../x'}).get('ok') is False)
    req('/lan/limit', {'mac': C1, 'down': 0, 'up': 0}); time.sleep(1)
    # by where it goes, with the real mihomo, asked the way an App from before 7.14 does
    if MIHOMO:
        R = HERE + '/../../pack/topflow_ui/proxy/rules'
        os.makedirs(H + '/proxy/rules', exist_ok=True)
        for f in os.listdir(R): shutil.copy(R + '/' + f, H + '/proxy/rules/')
        shutil.copy(MIHOMO, H + '/proxy/mihomo'); os.chmod(H + '/proxy/mihomo', 0o755)
        for n in ('ll-c1', 'll-c2'): os.makedirs('/etc/netns/' + n, exist_ok=True); open(f'/etc/netns/{n}/resolv.conf', 'w').write('nameserver 192.168.0.1\n')
        def site(name, ns='ll-c1', t=8): return x(['curl', '-s', '-m', str(t), '--noproxy', '*', f'http://{name}/'], ns, check=False, t=40).strip()
        def apps(): return req('/proxy')['apps']
        def until(f, t=90):
            e = time.time() + t
            while time.time() < e:
                if f(): return True
                time.sleep(1)
            return False
        r = req('/proxy/apps', {'id': 'video', 'to': '4G1'}); up_ = until(lambda: apps()['state'] == 'on' and not req('/proxy')['job']['kind'])
        p = req('/proxy'); ok('按应用分流：打开后 mihomo 跑起来，代理还是关的', up_ and p['state'] == 'off' and not p['on'], [r, p.get('apps'), p.get('error'), p.get('job')])
        ok('海外视频走 4G1', until(lambda: site('www.youtube.com') == '10.61.0.2', 30), [site('www.youtube.com'), x('ip rule', 'll-rt'), open('/tmp/topflow-mihomo.log').read()[-800:]])
        ok('别的照常走 5G', site('www.bilibili.com') == '10.60.0.2' and get() == '10.60.0.2', [site('www.bilibili.com'), get()])
        ok('第二台也一样', site('www.youtube.com', 'll-c2') == '10.61.0.2')
        req('/proxy/apps', {'id': 'video_cn', 'to': 'block'}); until(lambda: not req('/proxy')['job']['kind'])
        ok('国内视频不让用', site('www.bilibili.com', t=4) == '' and site('www.youtube.com') == '10.61.0.2', [site('www.bilibili.com', t=4)])
        req('/proxy/apps', {'id': 'download', 'to': '4G2'}); until(lambda: not req('/proxy')['job']['kind'])
        k = {a['id']: a for a in apps()['kinds']}; ok('4G2 没连上：先照常走，页面能看出来', k['download']['waiting'] and site('www.steamcontent.com') == '10.60.0.2', [k['download'], site('www.steamcontent.com')])
        ok('不认识的类不收', req('/proxy/apps', {'id': 'nope', 'to': '5G'}).get('ok') is False and req('/proxy/apps', {'id': 'game', 'to': 'proxy'}).get('ok') is False)
        link.terminate(); link.wait(); ok('服务退出时分流不断', site('www.youtube.com') == '10.61.0.2'); link = bg([LINKD], 'll-rt', ENV, 'linkd'); time.sleep(3)
        ok('服务回来后接着管', apps()['state'] == 'on' and site('www.youtube.com') == '10.61.0.2', apps())
        req('/proxy/apps', {'id': 'cn', 'to': '5G'}); until(lambda: not req('/proxy')['job']['kind']); req('/proxy/apps', {'id': 'intl', 'to': '4G1'}); until(lambda: not req('/proxy')['job']['kind'])
        ok('国内外分流：国内走 5G，其他走 4G1', until(lambda: site('www.baidu.com') == '10.60.0.2', 30) and site('www.google.com') == '10.61.0.2' and get() == '10.61.0.2', [site('www.baidu.com'), site('www.google.com'), get(), open('/tmp/topflow-mihomo.log').read()[-600:]])
        ok('分了类的还是按类走', site('www.youtube.com') == '10.61.0.2' and site('www.bilibili.com', t=4) == '')
        c = open(H + '/proxy/config.yaml').read(); ok('查网址也跟着卡走', 'rule-set:b-geosite-cn.mrs' in c and '#国内' in c and '#国外' in c, c[c.find('"dns"'):][:600])
        ok('新出现的国内网站：名单里还没有，先算国外', site('www.newcn.test') == '10.61.0.2')
        os.makedirs(T + '/geo/geosite', exist_ok=True); open(T + '/new.txt', 'w').write('+.newcn.test\n+.baidu.com\n')
        subprocess.run([MIHOMO, 'convert-ruleset', 'domain', 'text', T + '/new.txt', T + '/geo/geosite/cn.mrs'], capture_output=True)
        at0 = req('/proxy')['apps']['rules_at']; r = req('/proxy/rules', {}); until(lambda: not req('/proxy')['job']['kind'])
        p = req('/proxy'); ok('现在更新名单：下载到新的（这里只放了国内名单，别的下不到会说明）', p['apps']['rules_at'] > at0, [r, p['apps']['rules_at'], p['job']])
        ok('更新后它算国内了', until(lambda: site('www.newcn.test') == '10.60.0.2', 20), site('www.newcn.test'))
        c = open(H + '/proxy/config.yaml').read(); ok('名单设成每天自动更新', '"interval":\t86400' in c and '"type":\t"http"' in c, c[c.find('rule-providers'):][:400])
        req('/proxy/apps', {'id': 'cn', 'to': ''}); until(lambda: not req('/proxy')['job']['kind'])
        ok('只设了其他国家：国内照常', until(lambda: site('www.google.com') == '10.61.0.2', 20) and site('www.baidu.com') == '10.60.0.2', [site('www.baidu.com'), site('www.google.com')])
        req('/proxy/apps', {'id': '*', 'to': ''}); until(lambda: not req('/proxy')['job']['kind'])
        ok('全部关掉：mihomo 停掉，规则全清', until(lambda: apps()['state'] == 'off', 30) and get() == '10.60.0.2' and 'TFPROXY' not in x('iptables -t nat -S', 'll-rt') and not any(l.startswith(('9', '8')) for l in x('ip rule', 'll-rt').splitlines()), [apps(), x('ip rule', 'll-rt')])
    e = open(T + '/linkd.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
except Exception:
    import traceback; traceback.print_exc(); bad += 1
finally:
    if bad: print('--- linkd.log', open(f'{T}/linkd.log').read()[-2000:] if os.path.exists(f'{T}/linkd.log') else '')
    clean(); shutil.rmtree(T, ignore_errors=True)
print('失败', bad); sys.exit(bool(bad))
