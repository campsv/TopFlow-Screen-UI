#!/usr/bin/env python3
"""严格模式 on a network of its own, with the real mihomo: a phone asks for AI, 国外 and 国内 sites without a pause, each
site answers with the address it sees, and meanwhile the cards go down, programs are killed, the system "starts anew".
What each kind was ever seen by must be its own card only. strict_lab.py LINKD MIHOMO   (root, Linux with namespaces)"""
import json, os, shutil, subprocess, sys, tempfile, time
LINKD, MIHOMO = map(os.path.abspath, sys.argv[1:3]); HERE = os.path.dirname(os.path.abspath(__file__)); LP = 29894; DP = 29895
T = tempfile.mkdtemp(prefix='stlab-'); bad = 0; procs = []
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:1500], flush=True)
def x(c, ns=None, check=True, t=60):
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=t)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, log='x'):
    p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(f'{T}/{log}.out', 'a'), stderr=open(f'{T}/{log}.log', 'a')); procs.append(p); return p
NS = ['st-rt', 'st-net', 'st-vps', 'st-c1']
def clean():
    for p in procs:
        if p.poll() is None: p.terminate()
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split(): os.kill(int(pid), 9) if os.path.exists('/proc/' + pid) else None
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True); shutil.rmtree('/etc/netns/' + n, ignore_errors=True)
clean()
WEB = r'''
import http.server, os
NODE = b"""proxies:
  - {name: "JP 01", type: ss, server: 198.51.100.5, port: 8388, cipher: aes-128-gcm, password: pw1234, udp: true}
  - {name: "US 01", type: ss, server: 198.51.100.5, port: 8388, cipher: aes-128-gcm, password: pw1234, udp: true}
"""
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        p = self.path
        if p == '/204': self.send_response(204); self.end_headers(); return
        if p.startswith('/geo/') or p.startswith('/lists/'):
            f = os.path.dirname(os.path.abspath(__file__)) + p
            if not os.path.exists(f): self.send_response(404); self.end_headers(); return
            b = open(f, 'rb').read()
        elif p == '/sub': b = NODE
        else: b = self.client_address[0].encode()
        self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
http.server.ThreadingHTTPServer(('', 80), H).serve_forever()
'''
NAMES = ['www.baidu.com', 'www.google.com', 'chatgpt.com', 'www.bilibili.com', 'www.example.org', 'probe.test', 'cn.example.org', 'x.test']
try:
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    for i in (0, 1, 2):    # three cards out to the same internet
        x(f'ip link add w{i} type veth peer name n{i}'); x(f'ip link set w{i} netns st-rt'); x(f'ip link set n{i} netns st-net')
        x(f'ip addr add 10.6{i}.0.1/24 dev n{i}', 'st-net'); x(f'ip link set n{i} up', 'st-net'); x(f'sysctl -qw net.ipv4.conf.n{i}.proxy_arp=1', 'st-net')    # a card is point to point: everything is "on the link"
        x(f'ip addr add 10.6{i}.0.2/24 dev w{i}', 'st-rt'); x(f'ip link set w{i} up', 'st-rt'); x(f'iptables -t nat -A POSTROUTING -o w{i} -j MASQUERADE', 'st-rt')
        x(f'iptables -A OUTPUT -o w{i} -d 198.51.100.5 -p tcp --dport 8388', 'st-rt')       # who carries the node's traffic
    x('ip link add e0 type veth peer name v0'); x('ip link set e0 netns st-vps'); x('ip link set v0 netns st-net')
    for c in ('ip addr add 198.51.100.1/24 dev v0', 'ip link set v0 up', 'ip addr add 203.0.113.10/32 dev lo', 'sysctl -qw net.ipv4.ip_forward=1'): x(c, 'st-net')
    for c in ('ip addr add 198.51.100.5/24 dev e0', 'ip link set e0 up', 'ip route add default via 198.51.100.1'): x(c, 'st-vps')
    for c in ('ip link add br-lan type bridge', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip link set br-lan up', 'ip route add default via 10.60.0.1 dev w0',
              'sysctl -qw net.ipv4.ip_forward=1', 'iptables -P FORWARD DROP', 'iptables -A FORWARD -i br-lan -o w0 -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT'): x(c, 'st-rt')
    x('ip link add c1 type veth peer name p1'); x('ip link set c1 netns st-c1'); x('ip link set p1 netns st-rt'); x('ip link set p1 master br-lan', 'st-rt'); x('ip link set p1 up', 'st-rt')
    for c in ('ip link set c1 address 02:00:00:00:00:01', 'ip addr add 192.168.0.101/24 dev c1', 'ip link set c1 up', 'ip route add default via 192.168.0.1'): x(c, 'st-c1')
    os.makedirs('/etc/netns/st-c1', exist_ok=True); open('/etc/netns/st-c1/resolv.conf', 'w').write('nameserver 192.168.0.1\noptions timeout:2 attempts:1\n')
    open(T + '/web.py', 'w').write(WEB); bg([sys.executable, T + '/web.py'], 'st-net', log='web')
    os.makedirs(T + '/vps'); json.dump({"log-level": "warning", "mode": "direct", "ipv6": False, "hosts": {n: "203.0.113.10" for n in NAMES}, "dns": {"enable": True, "use-hosts": True, "nameserver": ["198.51.100.1"]},
                                        "listeners": [{"name": "in", "type": "shadowsocks", "listen": "0.0.0.0", "port": 8388, "cipher": "aes-128-gcm", "password": "pw1234", "udp": True}]}, open(T + '/vps/config.yaml', 'w'))
    bg([MIHOMO, '-d', T + '/vps'], 'st-vps', log='vps')
    UP = T + '/up.json'; json.dump({"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": "w2"}, open(UP, 'w'))
    open(T + '/dd.py', 'w').write('''import json, http.server
class D(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        b = json.loads(self.rfile.read(int(self.headers.get("content-length", 0))) or b"{}"); r = {}
        if b.get("method") == "status" and b.get("service", "").startswith("network.interface."):
            d = json.load(open("%s")).get(b["service"].split(".")[-1]); r = {"up": bool(d), "l3_device": d or ""}
        o = json.dumps({"result": r}).encode(); self.send_response(200); self.send_header("content-length", str(len(o))); self.end_headers(); self.wfile.write(o)
    do_GET = do_POST
http.server.ThreadingHTTPServer(("127.0.0.1", %d), D).serve_forever()
''' % (UP, DP))
    bg([sys.executable, T + '/dd.py'], 'st-rt', log='dd')
    H = T + '/home'; os.makedirs(H + '/proxy/rules')
    R = HERE + '/../../pack/topflow_ui/proxy/rules'
    for f in os.listdir(R): shutil.copy(R + '/' + f, H + '/proxy/rules/')
    shutil.copy(MIHOMO, H + '/proxy/mihomo'); os.chmod(H + '/proxy/mihomo', 0o755)
    os.makedirs(T + '/lists'); open(T + '/lists/my.list', 'w').write('DOMAIN-SUFFIX,example.org\nUSER-AGENT,Foo*\n')
    ENV = dict(LINK_HOME=H, LINK_DIR=T, LINK_QMI_DIR=T, LINK_PORT=str(LP), LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_QUICK='1', LINK_BLOCK_ADS='file://' + T + '/ads.txt', LINK_BLOCK_BAD='file://' + T + '/bad.txt',
               PROXY_HOSTS=','.join(n + '=203.0.113.10' for n in NAMES), PROXY_RULES_URL='http://203.0.113.10', PROXY_PROBE='http://probe.test/204')
    link = bg([LINKD], 'st-rt', ENV, 'linkd'); time.sleep(2)
    def req(path, body=None, raw=None):
        c = ['curl', '-s', '-m', '40', '--noproxy', '*', f'http://127.0.0.1:{LP}{path}'] + (['-X', 'POST', '-d', json.dumps(body)] if body is not None else ['-X', 'POST', '--data-binary', '@' + raw] if raw else [])
        r = x(c, 'st-rt', check=False)
        try: return json.loads(r)
        except ValueError: return r
    def rp(): return req('/proxy/rp')
    def idle(t=90):
        e = time.time() + t
        while time.time() < e:
            s = rp()
            if isinstance(s, dict) and not s['job']['kind'] and s['state'] != 'starting': return s
            time.sleep(.4)
        return rp()
    def go(what, body): r = req('/proxy/rp/' + what, body); return r if not isinstance(r, dict) or r.get('ok') is False else idle()
    def site(name, t=8): return x(['curl', '-s', '-m', str(t), '--noproxy', '*', f'http://{name}/'], 'st-c1', check=False, t=40).strip()
    def until(f, t=40):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(1)
        return False
    C5, C41, C42, VPS = '10.60.0.2', '10.61.0.2', '10.62.0.2', '198.51.100.5'

    for i in (1, 2): x(f'iptables -A FORWARD -i br-lan -o w{i} -j ACCEPT', 'st-rt')     # as the device's own firewall: home may go out by any card
    for a in ('1.1.1.1', '8.8.8.8', '223.5.5.5'):
        for i in (0, 1, 2): x(f'iptables -A OUTPUT -o w{i} -d {a}', 'st-rt')               # who is asked for names, and by which card
    os.makedirs(T + '/etc/init.d'); os.makedirs(T + '/etc/rc.d'); GUARD = H + '/scripts/strict_guard.sh'; os.makedirs(H + '/scripts')
    for f in ('strict_guard.sh', 'proxy_off.sh'): shutil.copy(HERE + '/../../pack/topflow_ui/scripts/' + f, H + '/scripts/')
    GENV = dict(GUARD_ETC=T + '/etc', GUARD_DONE=T + '/guard.done', TOPFLOW_UI_DIR=H, GUARD_GRACE='6'); ENV.update(GENV)
    link.terminate(); link.wait(); link = bg([LINKD], 'st-rt', ENV, 'linkd'); time.sleep(2)
    sp = lambda: req('/split'); kind = lambda i: [k for k in sp()['kinds'] if k['id'] == i][0]
    def split(path, body):
        for _ in range(60):
            r = req('/split/' + path, body)
            if not (isinstance(r, dict) and r.get('ok') is False and '尚未完成' in json.dumps(r, ensure_ascii=False)): break
            time.sleep(.5)
        idle(); return r
    # the phone: every kind over and over, by its name and by an address it still knows from before
    open(T + '/phone.py', 'w').write(r'''
import http.client, json, socket, sys, threading, time
OUT = sys.argv[1]; L = threading.Lock(); f = open(OUT, 'a', buffering=1)
def note(k, a):
    with L: f.write(json.dumps([time.time(), k, a]) + '\n')
def ask(host, addr, src=None):
    c = http.client.HTTPConnection(addr or host, 80, timeout=2, source_address=(src, 0) if src else None)
    try: c.request('GET', '/', headers={'Host': host}); return c.getresponse().read().decode()
    except Exception: return ''
    finally: c.close()
def loop(k, host, addr):
    while True: note(k, ask(host, addr)); time.sleep(.12)
def hold(k, host):                     # one connection that stays open, asked again and again
    while True:
        c = http.client.HTTPConnection(host, 80, timeout=2)
        try:
            while True: c.request('GET', '/', headers={'Host': host, 'Connection': 'keep-alive'}); note(k, c.getresponse().read().decode()); time.sleep(.2)
        except Exception: c.close(); time.sleep(.3)
for k, h in (('ai', 'chatgpt.com'), ('intl', 'www.google.com'), ('cn', 'www.baidu.com')):
    threading.Thread(target=loop, args=(k, h, None), daemon=True).start()
    threading.Thread(target=loop, args=(k, h, '203.0.113.10'), daemon=True).start()
while True: time.sleep(1)
''')
    SEEN = T + '/seen'; open(SEEN, 'w').close(); bg([sys.executable, T + '/phone.py', SEEN], 'st-c1', log='phone')
    def seen(t0, t1=None):
        d = {'ai': set(), 'intl': set(), 'cn': set()}; n = {'ai': 0, 'intl': 0, 'cn': 0}
        for l in open(SEEN):
            try: t, k, a = json.loads(l)
            except ValueError: continue
            if t >= t0 and (t1 is None or t <= t1): n[k] += 1; (d[k].add(a) if a else None)
        return d, n
    def only(name, t0, ai=(C5,), intl=(C5,), cn=(C41,)):     # nothing else was ever seen since t0
        time.sleep(2.5); d, n = seen(t0); good = d['ai'] <= set(ai) and d['intl'] <= set(intl) and d['cn'] <= set(cn) and min(n.values()) > 2
        ok(name, good, [{k: sorted(v) for k, v in d.items()}, n])
    def works(t=60, **want):                                    # and it works (again)
        def f():
            time.sleep(1); d, _ = seen(time.time() - 1.2); return all((d[k] == {v}) if v else not d[k] for k, v in want.items())
        return until(f, t)
    ALL = {"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": "w2"}
    def card(i, on):                    # a card goes or comes, and the system takes another one for its default way out, as mwan3 does
        k = ['zte_mwan2', 'zte_mwan4', 'zte_mwan3'][i]; u = json.load(open(UP)); u[k] = ALL[k] if on else None
        x(f'ip link set w{i} {"up" if on else "down"}', 'st-rt'); json.dump(u, open(UP, 'w'))
        first = [v for kk, v in (('zte_mwan2', 'w0'), ('zte_mwan4', 'w1'), ('zte_mwan3', 'w2')) if u[kk]][0]
        x(f'ip route replace default via 10.6{first[1]}.0.1 dev {first}', 'st-rt')
    def kill_mihomo():
        try: pid = int(open(H + '/proxy/mihomo.pid').read()); pid > 1 and os.kill(pid, 9)      # 0: none is running
        except (OSError, ValueError): pass
    def rules(): return x('ip rule show', 'st-rt')
    def guarded(): return os.path.lexists(T + '/etc/rc.d/S21topflow-guard') and os.path.exists(T + '/etc/init.d/topflow-guard')

    # as the user has it: AI and 国外 by card 1, 国内 by card 2
    split('to', {'set': {'ai': '5G', 'intl': '5G', 'cn': '4G1'}}); split('mode', {'mode': 'kind'})
    ok('AI 和国外走卡 1，国内走卡 2', works(ai=C5, intl=C5, cn=C41), [seen(time.time() - 3), sp()])
    s = sp(); ok('没打开时是原来的样子', s['strict'] is False and s['guard'] is False and not guarded() and kind('intl')['then'] == ['4G1', 'DIRECT'] and kind('cn')['then'] == ['DIRECT'] and kind('ai')['stop'], s)
    # what it is like without it: the leaks are real in this lab
    t = time.time(); card(1, False); works(20, cn=C5); d, _ = seen(t); ok('（对照）不打开：卡 2 断线，国内从卡 1 出去', C5 in d['cn'], d); card(1, True); works(cn=C41)
    t = time.time(); kill_mihomo(); time.sleep(6); d, _ = seen(t); ok('（对照）不打开：分流程序退出，国内从卡 1 出去', C5 in d['cn'], d); works(ai=C5, intl=C5, cn=C41)

    r = split('strict', {'on': True}); s = sp()
    ok('打开严格模式', isinstance(r, dict) and r.get('strict') is True and s['strict'] and all(kind(k)['stop'] and kind(k)['then'] == [] for k in ('ai', 'intl', 'cn')), [r, s])
    ok('照常能用', works(ai=C5, intl=C5, cn=C41), seen(time.time() - 3)); ok('开机保护放好了', until(lambda: guarded() and sp()['guard'], 15), os.listdir(T + '/etc/rc.d'))
    c = json.load(open(H + '/proxy/config.yaml')); np = c['dns']['nameserver-policy']; k0 = list(np)[0]
    ok('AI 的网址从 AI 自己的出口查，排在国内前面', 'ai' in k0 and all(v.endswith('#AI') for v in np[k0]) and list(np)[1].endswith('geosite-cn.mrs'), np)
    t = time.time()
    card(1, False); works(20, cn=None); time.sleep(8); only('卡 2 断线：国内断网，不去卡 1；AI、国外照常', t); d, _ = seen(time.time() - 3); ok('这时 AI、国外是通的，国内不通', d['ai'] == {C5} and d['intl'] == {C5} and not d['cn'], d)
    s = sp(); ok('页面写明：国内暂时停用', kind('cn')['waiting'] and kind('cn')['stop'] and kind('cn')['now'] == 'block', kind('cn'))
    t = time.time(); card(1, True); ok('卡 2 回来：国内恢复', works(cn=C41)); only('恢复时也没有走错', t)
    t = time.time(); card(0, False); works(20, ai=None, intl=None); time.sleep(8); only('卡 1 断线（系统默认改到卡 2）：AI、国外断网，不去卡 2；国内照常', t); ok('国内是通的', works(10, cn=C41)); t = time.time(); card(0, True); ok('卡 1 回来：恢复', works(ai=C5, intl=C5)); only('恢复时也没有走错', t)
    t = time.time(); card(0, False); card(1, False); time.sleep(6); only('两张都断，卡 3 还在：全部断网，不去卡 3', t); card(1, True); card(0, True); works(ai=C5, intl=C5, cn=C41)
    # the card is there but nothing gets through: 国外 used to try the next one
    ok('国外、国内在 mihomo 里只有自己的卡，没有备用', [g['proxies'] for n in ('国外', '国内', 'AI') for g in json.load(open(H + '/proxy/config.yaml'))['proxy-groups'] if g['name'] == n] == [['走5G'], ['走4G1'], ['走5G']])
    t = time.time(); kill_mihomo(); time.sleep(1); ok('分流程序退出：路还是关着的', 'unreachable default' in x('ip route show table 5252', 'st-rt') and '\n90:' in rules()); ok('自己恢复', works(ai=C5, intl=C5, cn=C41)); only('退出到恢复，没有一次走错', t)
    # it does not come back: the page says so
    os.rename(H + '/proxy/mihomo', H + '/proxy/mihomo.x'); t = time.time(); kill_mihomo(); time.sleep(9); ok('起不来：页面写明已断网', sp()['cut'] and sp()['state'] == 'down', sp()['state']); only('起不来：一直断网', t)
    d, _ = seen(time.time() - 4); ok('起不来：什么都出不去', not any(d.values()), d); os.rename(H + '/proxy/mihomo.x', H + '/proxy/mihomo'); ok('能起来了：自己恢复', works(ai=C5, intl=C5, cn=C41)); ok('页面也恢复', not sp()['cut'])
    # the service goes, all of it goes, it starts again
    t = time.time(); link.terminate(); link.wait(); time.sleep(2); link = bg([LINKD], 'st-rt', ENV, 'linkd'); time.sleep(4); idle(); only('服务重启（升级时）：没有走错', t); ok('照常能用', works(ai=C5, intl=C5, cn=C41))
    t = time.time(); link.kill(); link.wait(); kill_mihomo(); time.sleep(5); d, _ = seen(time.time() - 3); ok('服务和分流都没了：断网', not any(d.values()), d); link = bg([LINKD], 'st-rt', ENV, 'linkd'); ok('服务回来：恢复', works(ai=C5, intl=C5, cn=C41)); only('从头到尾没有走错', t)
    # changes while it runs
    t = time.time(); split('to', {'id': 'video_cn', 'to': '4G2'}); split('to', {'id': 'video_cn', 'to': ''}); go('update', {}); idle(); only('改设置、更新名单时没有走错', t)
    x(['ip', 'netns', 'exec', 'st-c1', 'true']); bg([sys.executable, '-c', open(T + '/phone.py').read().split("for k, h in")[0] + "hold('hold', 'chatgpt.com')", T + '/held'], 'st-c1', log='held'); time.sleep(3)
    split('to', {'id': 'ai', 'to': '4G2'}); t = time.time(); time.sleep(3); h = [json.loads(l) for l in open(T + '/held')]; ok('AI 改到卡 3：一直开着的连接也换过去', h and h[0][2] == C5 and {a for tt, _, a in h if tt > t + .5} == {C42}, h[-5:]); only('AI 只在卡 3', t, ai=(C42,))
    t = time.time(); card(2, False); works(20, ai=None); time.sleep(5); only('卡 3 断线：AI 断网', t, ai=(C42,)); card(2, True); works(ai=C42); split('to', {'id': 'ai', 'to': '5G'}); works(ai=C5)
    # an app kind and a rule of one's own
    split('to', {'id': 'video_cn', 'to': '4G2'}); ok('国内视频走卡 3', until(lambda: site('www.bilibili.com', 4) == C42)); card(2, False); ok('卡 3 断线：国内视频停用，不跟随国内', until(lambda: site('www.bilibili.com', 3) == '', 20) and [site('www.bilibili.com', 3) for _ in range(3)] == ['', '', ''], site('www.bilibili.com', 3)); k = kind('video_cn'); ok('页面写明', k['stop'] and k['waiting'], k)
    card(2, True); split('to', {'id': 'video_cn', 'to': ''})
    s = go('rule', {'index': -1, 'at': 0, 'rule': {'type': 'DOMAIN', 'value': 'x.test', 'to': '4G2'}}); ok('自己写的规则也一样', until(lambda: site('x.test', 4) == C42)); card(2, False); time.sleep(6); ok('卡断线就停用，不落到下一条', site('x.test', 3) == ''); card(2, True); go('rule', {'index': 0, 'del': True})
    s = go('group', {'name': '', 'group': {'name': '手选', 'type': 'select', 'use': ['4G2', '5G']}}); go('rule', {'index': -1, 'at': 0, 'rule': {'type': 'DOMAIN', 'value': 'x.test', 'to': '手选'}}); ok('手动选择的策略组', until(lambda: site('x.test', 4) == C42), site('x.test', 4)); card(2, False); time.sleep(6)
    ok('选中的卡断线：停用，不换成另一个成员', [site('x.test', 3) for _ in range(3)] == ['', '', '']); go('pick', {'group': '手选', 'name': '走5G'}); ok('手动换一个就通', until(lambda: site('x.test', 4) == C5)); card(2, True); go('rule', {'index': 0, 'del': True}); go('group', {'name': '手选', 'del': True})
    # names: AI's are asked by AI's card
    def asked(a): return [int([l for l in x(f'iptables -vnxL OUTPUT', 'st-rt').splitlines() if a in l and f' w{i} ' in l][0].split()[0]) for i in (0, 1, 2)]
    split('to', {'id': 'ai', 'to': '4G2'}); works(ai=C42); b = [asked('1.1.1.1'), asked('8.8.8.8')]; site('claude.ai', 4); a = [asked('1.1.1.1'), asked('8.8.8.8')]
    ok('AI 走卡 3、国外走卡 1 时，查 claude.ai 只经过卡 3', a[0][2] > b[0][2] and a[0][0] == b[0][0] and a[1][0] == b[1][0] and a[0][1] == b[0][1], [b, a]); split('to', {'id': 'ai', 'to': '5G'}); works(ai=C5)
    # a device kept to one card
    M = '02:00:00:00:00:01'; dev = lambda: [d for d in sp()['devices'] if d['mac'].lower() == M][0]
    split('device', {'mac': M, 'to': '4G2'}); ok('这台设备只用卡 3', works(ai=C42, intl=C42, cn=C42), [seen(time.time() - 2), rules()]); T3 = dict(ai=(C42,), intl=(C42,), cn=(C42,))
    t = time.time(); card(2, False); time.sleep(12); only('卡 3 断线：这台设备断网，不去别的卡', t, **T3); ok('页面写明已断网', dev()['cut'] and dev()['waiting'], dev()); card(2, True); ok('恢复', works(ai=C42, intl=C42, cn=C42)); only('恢复时没有走错', t, **T3)
    t = time.time(); link.terminate(); link.wait(); link = bg([LINKD], 'st-rt', ENV, 'linkd'); time.sleep(6); only('服务重启：没有走错', t, **T3)
    t = time.time(); x('ip addr add 192.168.0.177/24 dev c1', 'st-c1'); x('ip addr del 192.168.0.101/24 dev c1', 'st-c1'); x('ip addr add 192.168.0.177/24 dev c1', 'st-c1', check=False); x('ip route replace default via 192.168.0.1', 'st-c1'); time.sleep(14); only('设备换了地址：没有走错', t, **T3); ok('新地址也走卡 3', works(80, ai=C42, cn=C42), [seen(time.time() - 2), rules()])
    x('ip addr add 192.168.0.101/24 dev c1', 'st-c1'); x('ip addr del 192.168.0.177/24 dev c1', 'st-c1'); x('ip addr add 192.168.0.101/24 dev c1', 'st-c1', check=False); x('ip route replace default via 192.168.0.1', 'st-c1')
    t = time.time(); kill_mihomo(); time.sleep(5); only('分流程序退出，不影响这台设备', t, **T3); idle(); split('device', {'mac': M, 'to': ''}); ok('改回跟随分流', works(ai=C5, intl=C5, cn=C41))
    # the system starts: everything of ours is gone, the script comes first
    def reboot():
        global link
        link.kill(); link.wait(); kill_mihomo()
        for c in ('ip rule flush', 'ip rule add pref 32766 lookup main', 'ip rule add pref 32767 lookup default', 'ip -6 rule flush', 'ip route flush table 5252', 'ip route flush table 5280', 'ip route flush table 5281', 'ip route flush table 5282', 'iptables -t nat -F PREROUTING', 'iptables -t nat -F TFPROXY', 'iptables -t nat -X TFPROXY',
                  'iptables -D FORWARD -j TFPROXY', 'iptables -F TFPROXY', 'iptables -X TFPROXY', 'iptables -D INPUT -j TFPROXY_IN', 'iptables -F TFPROXY_IN', 'iptables -X TFPROXY_IN'): x(c, 'st-rt', check=False)
        if os.path.exists(T + '/guard.done'): os.unlink(T + '/guard.done')
    reboot(); time.sleep(3); d, _ = seen(time.time() - 1.5); ok('（对照）没有开机保护：重启后全部从卡 1 出去', d['cn'] == {C5}, d)
    genv = dict(os.environ, **GENV); boot = lambda: subprocess.run(['ip', 'netns', 'exec', 'st-rt', T + '/etc/rc.d/S21topflow-guard', 'boot'], env=genv, capture_output=True, text=True, timeout=10)
    boot(); time.sleep(3); t = time.time(); d, _ = seen(time.time() - 1.5); ok('开机保护：服务启动前全部断网', not any(d.values()), [d, rules()])
    x('ip rule del pref 90', 'st-rt'); x('iptables -t nat -F PREROUTING', 'st-rt'); time.sleep(3); t = time.time(); d, _ = seen(t - 1); ok('网络和防火墙启动时清掉规则：一秒内补上', not any(d.values()) and '\n90:' in rules(), d)
    link = bg([LINKD], 'st-rt', ENV, 'linkd'); ok('服务启动后接手，恢复上网', works(ai=C5, intl=C5, cn=C41), sp()); only('开机到恢复没有走错', t); ok('接手后脚本停下', os.path.exists(T + '/guard.done')); time.sleep(2)
    ok('规则没有重复', all(rules().count(f'\n{p}:') == 1 for p in (80, 81, 82, 90)), rules())
    # an older version was put back: it does not know the script
    reboot(); os.rename(GUARD, GUARD + '.x'); boot(); time.sleep(3); d, _ = seen(time.time() - 1.5); ok('退回旧版后第一次开机：先断网', not any(d.values()), d); ok('然后自己撤掉', until(lambda: not guarded() and '\n90:' not in rules() and 'TFPROXY' not in x('iptables -t nat -S', 'st-rt'), 20), rules()); os.rename(GUARD + '.x', GUARD)
    link = bg([LINKD], 'st-rt', ENV, 'linkd'); ok('再装回来：照常，保护也放回去', works(ai=C5, intl=C5, cn=C41) and until(guarded, 20))
    # nothing left to keep: only a device had a card, then not even that
    split('device', {'mac': M, 'to': '4G2'}); split('mode', {'mode': 'none'}); ok('不分流，但有设备指定了卡：保护还在', works(ai=C42, cn=C42) and guarded()); reboot(); x('ip rule del pref 84', 'st-rt', check=False); boot(); time.sleep(2); t = time.time(); link = bg([LINKD], 'st-rt', ENV, 'linkd'); ok('开机后这台设备走卡 3', works(ai=C42, intl=C42, cn=C42), [seen(time.time() - 2), rules()]); only('没有走错', t, **T3); ok('其他设备放行', until(lambda: '\n90:' not in rules(), 15), rules())
    split('device', {'mac': M, 'to': ''}); ok('都没有了：保护拿走', until(lambda: not guarded(), 15)); ok('照常上网', works(ai=C5, cn=C5), rules())
    split('mode', {'mode': 'kind'}); ok('重新打开分流：严格模式还在', works(ai=C5, intl=C5, cn=C41) and sp()['strict'] and until(guarded, 15))
    # off again: the old ways are back
    split('strict', {'on': False}); s = sp(); ok('关闭严格模式', s['strict'] is False and not kind('intl')['stop'] and kind('intl')['then'] == ['4G1', 'DIRECT'], s); ok('保护拿走，路不再关着', until(lambda: not guarded(), 15) and 'unreachable' not in x('ip route show table 5252', 'st-rt'))
    card(1, False); ok('卡 2 断线：国内又会换到卡 1', works(30, cn=C5), seen(time.time() - 2)); card(1, True); works(cn=C41)
    # the rescue script, with everything stuck
    split('strict', {'on': True}); until(guarded, 15); split('device', {'mac': M, 'to': '4G2'}); link.kill(); link.wait(); kill_mihomo(); card(2, False); time.sleep(2); d, _ = seen(time.time() - 1.5); ok('全部停掉：断网', not any(d.values()), d)
    e = dict(genv, TOPFLOW_API=f'http://127.0.0.1:{LP}'); subprocess.run(['ip', 'netns', 'exec', 'st-rt', 'sh', H + '/scripts/proxy_off.sh'], env=e, capture_output=True, timeout=120)
    ok('proxy_off.sh：恢复直接上网', works(20, ai=C5, cn=C5), [rules(), x('iptables -S', 'st-rt')]); ok('开机保护、严格模式都关掉', not guarded() and json.load(open(H + '/proxy/proxy.json'))['strict'] is False)
except Exception as e:
    import traceback; traceback.print_exc(); ok('没出错', False, e)
finally:
    if bad: print(open(T + '/linkd.log').read()[-1500:] if os.path.exists(T + '/linkd.log') else '')
    clean(); shutil.rmtree(T, ignore_errors=True)
print(f'\n{bad} 处失败'); sys.exit(bool(bad))
