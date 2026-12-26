#!/usr/bin/env python3
"""规则分流 on a network of its own, with the real mihomo: three cards out to one internet, a proxy server, a web
site that answers with the address it sees. rp_lab.py LINKD MIHOMO   (root, Linux with namespaces, iproute2, iptables)"""
import json, os, shutil, subprocess, sys, tempfile, time
LINKD, MIHOMO = map(os.path.abspath, sys.argv[1:3]); HERE = os.path.dirname(os.path.abspath(__file__)); LP = 29890; DP = 29891
T = tempfile.mkdtemp(prefix='rplab-'); bad = 0; procs = []
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:1500], flush=True)
def x(c, ns=None, check=True, t=60):
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=t)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, log='x'):
    p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(f'{T}/{log}.out', 'a'), stderr=open(f'{T}/{log}.log', 'a')); procs.append(p); return p
NS = ['rp-rt', 'rp-net', 'rp-vps', 'rp-c1']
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
        x(f'ip link add w{i} type veth peer name n{i}'); x(f'ip link set w{i} netns rp-rt'); x(f'ip link set n{i} netns rp-net')
        x(f'ip addr add 10.6{i}.0.1/24 dev n{i}', 'rp-net'); x(f'ip link set n{i} up', 'rp-net'); x(f'sysctl -qw net.ipv4.conf.n{i}.proxy_arp=1', 'rp-net')    # a card is point to point: everything is "on the link"
        x(f'ip addr add 10.6{i}.0.2/24 dev w{i}', 'rp-rt'); x(f'ip link set w{i} up', 'rp-rt'); x(f'iptables -t nat -A POSTROUTING -o w{i} -j MASQUERADE', 'rp-rt')
        x(f'iptables -A OUTPUT -o w{i} -d 198.51.100.5 -p tcp --dport 8388', 'rp-rt')       # who carries the node's traffic
    x('ip link add e0 type veth peer name v0'); x('ip link set e0 netns rp-vps'); x('ip link set v0 netns rp-net')
    for c in ('ip addr add 198.51.100.1/24 dev v0', 'ip link set v0 up', 'ip addr add 203.0.113.10/32 dev lo', 'sysctl -qw net.ipv4.ip_forward=1'): x(c, 'rp-net')
    for c in ('ip addr add 198.51.100.5/24 dev e0', 'ip link set e0 up', 'ip route add default via 198.51.100.1'): x(c, 'rp-vps')
    for c in ('ip link add br-lan type bridge', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip link set br-lan up', 'ip route add default via 10.60.0.1 dev w0',
              'sysctl -qw net.ipv4.ip_forward=1', 'iptables -P FORWARD DROP', 'iptables -A FORWARD -i br-lan -o w0 -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT'): x(c, 'rp-rt')
    x('ip link add c1 type veth peer name p1'); x('ip link set c1 netns rp-c1'); x('ip link set p1 netns rp-rt'); x('ip link set p1 master br-lan', 'rp-rt'); x('ip link set p1 up', 'rp-rt')
    for c in ('ip link set c1 address 02:00:00:00:00:01', 'ip addr add 192.168.0.101/24 dev c1', 'ip link set c1 up', 'ip route add default via 192.168.0.1'): x(c, 'rp-c1')
    os.makedirs('/etc/netns/rp-c1', exist_ok=True); open('/etc/netns/rp-c1/resolv.conf', 'w').write('nameserver 192.168.0.1\noptions timeout:2 attempts:1\n')
    open(T + '/web.py', 'w').write(WEB); bg([sys.executable, T + '/web.py'], 'rp-net', log='web')
    os.makedirs(T + '/vps'); json.dump({"log-level": "warning", "mode": "direct", "ipv6": False, "hosts": {n: "203.0.113.10" for n in NAMES}, "dns": {"enable": True, "use-hosts": True, "nameserver": ["198.51.100.1"]},
                                        "listeners": [{"name": "in", "type": "shadowsocks", "listen": "0.0.0.0", "port": 8388, "cipher": "aes-128-gcm", "password": "pw1234", "udp": True}]}, open(T + '/vps/config.yaml', 'w'))
    bg([MIHOMO, '-d', T + '/vps'], 'rp-vps', log='vps')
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
    bg([sys.executable, T + '/dd.py'], 'rp-rt', log='dd')
    H = T + '/home'; os.makedirs(H + '/proxy/rules')
    R = HERE + '/../../pack/topflow_ui/proxy/rules'
    for f in os.listdir(R): shutil.copy(R + '/' + f, H + '/proxy/rules/')
    shutil.copy(MIHOMO, H + '/proxy/mihomo'); os.chmod(H + '/proxy/mihomo', 0o755)
    os.makedirs(T + '/lists'); open(T + '/lists/my.list', 'w').write('DOMAIN-SUFFIX,example.org\nUSER-AGENT,Foo*\n')
    ENV = dict(LINK_HOME=H, LINK_DIR=T, LINK_QMI_DIR=T, LINK_PORT=str(LP), LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_QUICK='1', LINK_BLOCK_ADS='file://' + T + '/ads.txt', LINK_BLOCK_BAD='file://' + T + '/bad.txt',
               PROXY_HOSTS=','.join(n + '=203.0.113.10' for n in NAMES), PROXY_RULES_URL='http://203.0.113.10', PROXY_PROBE='http://probe.test/204')
    link = bg([LINKD], 'rp-rt', ENV, 'linkd'); time.sleep(2)
    def req(path, body=None, raw=None):
        c = ['curl', '-s', '-m', '40', '--noproxy', '*', f'http://127.0.0.1:{LP}{path}'] + (['-X', 'POST', '-d', json.dumps(body)] if body is not None else ['-X', 'POST', '--data-binary', '@' + raw] if raw else [])
        r = x(c, 'rp-rt', check=False)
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
    def site(name, t=8): return x(['curl', '-s', '-m', str(t), '--noproxy', '*', f'http://{name}/'], 'rp-c1', check=False, t=40).strip()
    def until(f, t=40):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(1)
        return False
    C5, C41, C42, VPS = '10.60.0.2', '10.61.0.2', '10.62.0.2', '198.51.100.5'

    ok('还没设过：开着的是 0 条规则', rp()['made'] is False and rp()['rules'] == [])
    # coming from 7.13: 国内外分流 set (国外 5G, 国内 4G1, 海外 AI 4G2), rules made once and switched off, 智能分流 on as well
    link.terminate(); link.wait(); pj = json.load(open(H + '/proxy/proxy.json')); pj['apps'] = {'intl': '5G', 'cn': '4G1', 'ai': '4G2'}; json.dump(pj, open(H + '/proxy/proxy.json', 'w'))
    json.dump({'on': False, 'made': True, 'via': [], 'groups': [], 'sets': [], 'rules': [{'type': 'DOMAIN', 'value': 'mine.test', 'to': '5G'}, {'type': 'FINAL', 'to': 'DIRECT'}]}, open(H + '/proxy/rules.json', 'w'))
    json.dump({'devices': [], 'balance': 1}, open(H + '/lan.json', 'w'))
    link = bg([LINKD], 'rp-rt', ENV, 'linkd'); time.sleep(3)
    s = idle(); until(lambda: rp()['state'] == 'on'); s = rp(); sp = lambda: req('/split')
    ok('从 7.13 升上来：原来的国内外分流接着用，不用重新设', s['on'] and sp()['mode'] == 'kind' and [k_['to'] for k_ in sp()['kinds'][:3]] == ['5G', '4G2', '4G1'] and 'apps' not in json.load(open(H + '/proxy/proxy.json')), [s, sp()])
    ok('和它冲突的智能分流关掉', req('/lan')['balance']['mode'] == 0); ok('以前写过、没开着的规则收起来，没有丢', sp()['old'] and 'mine.test' in open(H + '/proxy/rules-old.json').read())
    g = {a['name']: a for a in s.get('groups', [])}
    ok('生成规则与策略组：AI 断线停用', s['on'] and s['state'] == 'on' and g['国内']['use'][0] == '4G1' and g['国外']['use'][0] == '5G' and g['AI']['use'] == ['4G2'] and g['AI']['stop']
       and [r['type'] for r in s['rules']][-1] == 'FINAL' and s['rules'][0]['to'] == 'AI', s)
    ok('国内网站走 4G1', until(lambda: site('www.baidu.com') == C41), [site('www.baidu.com'), open('/tmp/topflow-mihomo.log').read()[-800:]])
    ok('国外网站走 5G', site('www.google.com') == C5, site('www.google.com'))
    ok('AI 走 4G2', site('chatgpt.com') == C42, site('chatgpt.com'))
    c = open(H + '/proxy/config.yaml').read()
    ok('查网址也跟着走：国外从 5G 查，国内从 4G1 查', '#国外' in c and 'rule-set:b-geosite-cn.mrs' in c and '#国内' in c, c[c.find('"dns"'):][:900])
    # AI's card goes: AI stops, rather than going out by another card
    json.dump({"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": None}, open(UP, 'w'))
    ok('AI 卡断线：AI 停用，不换卡', until(lambda: site('chatgpt.com', 4) == '' and site('www.google.com', 4) == C5, 30) and site('chatgpt.com', 4) == '', [site('chatgpt.com', 4), json.dumps(json.load(open(H + '/proxy/config.yaml')).get('proxy-groups'))[:600]])
    json.dump({"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": "w2"}, open(UP, 'w'))
    ok('AI 卡回来：接着走 4G2', until(lambda: site('chatgpt.com') == C42, 30), site('chatgpt.com'))
    # the simple page: by where it goes
    kind = lambda i: [k_ for k_ in sp()['kinds'] if k_['id'] == i][0]
    def split(path, body): r_ = req('/split/' + path, body); idle(); return r_
    ok('分流页：每一类设成什么、现在走哪里、断线怎么办', (kind('intl')['now'], kind('ai')['now'], kind('cn')['now']) == ('5G', '4G2', '4G1') and kind('ai')['stop'] and kind('intl')['then'] == ['4G1', 'DIRECT'] and not kind('intl')['stop'], sp()['kinds'][:3])
    split('to', {'set': {'intl': '4G1', 'cn': '5G'}}); ok('国外、国内一次对调', until(lambda: site('www.google.com') == C41, 20) and site('www.baidu.com') == C5 and site('chatgpt.com') == C42 and [q for q in rp()['groups'] if q['name'] == '国外'][0]['use'] == ['4G1', '5G', 'DIRECT'], sp()['kinds'][:3])
    split('to', {'id': 'ai', 'to': ''}); ok('AI 改成跟着国外', until(lambda: site('chatgpt.com') == C41, 20) and kind('ai')['to'] == '' and kind('ai')['now'] == '4G1', kind('ai'))
    split('to', {'id': 'ai', 'to': 'block'}); ok('AI 停用', until(lambda: site('chatgpt.com', 4) == '', 20) and kind('ai')['to'] == 'block')
    split('to', {'id': 'video_cn', 'to': '4G2'}); ok('一类应用单独走：排在国内名单前面', until(lambda: site('www.bilibili.com') == C42, 20) and [r['value'] for r in rp()['rules']] == ['海外 AI', '国内视频', '国内名单', '中国 IP', ''], rp()['rules'])
    split('to', {'id': 'bank', 'to': '5G'}); ok('再加一类：按原来的先后排', [r['value'] for r in rp()['rules']][:3] == ['海外 AI', '网银支付', '国内视频'], rp()['rules'])
    split('to', {'set': {'bank': '', 'video_cn': '', 'intl': '5G', 'cn': '4G1', 'ai': '4G2'}}); ok('都改回来', until(lambda: site('www.bilibili.com') == C41, 20) and site('chatgpt.com') == C42 and len(rp()['rules']) == 4, rp()['rules'])
    ok('写错的不收', all(req('/split/to', b_).get('ok') is False for b_ in ({'id': 'nope', 'to': '5G'}, {'id': 'cn', 'to': 'block'}, {'id': 'cn', 'to': 'proxy'}, {'id': 'cn', 'to': '6G'}, {'id': 'cn'})) and req('/split/mode', {'mode': 'x'}).get('ok') is False and kind('cn')['to'] == '4G1')
    M = '02:00:00:00:00:01'; dev = lambda: [d_ for d_ in sp()['devices'] if d_['mac'].lower() == M]
    split('device', {'mac': M, 'to': '4G2'}); ok('这台设备例外：只走 4G2', until(lambda: site('www.google.com') == C42, 20) and dev()[0]['to'] == '4G2' and not dev()[0]['waiting'], [dev(), site('www.google.com')])
    split('device', {'mac': M, 'to': 'direct'}); ok('改成照常：不归分流管，也不再只走那张卡', until(lambda: x(['curl', '-s', '-m', '5', '--noproxy', '*', 'http://203.0.113.10/'], 'rp-c1', check=False).strip() == C5, 20) and dev()[0]['to'] == 'direct' and req('/lan')['devices'] == [], [dev(), req('/lan')['devices']])
    split('device', {'mac': M, 'to': ''}); ok('改回跟着分流', until(lambda: site('chatgpt.com') == C42, 20) and dev() == [], dev())
    split('mode', {'mode': 'share', 'by': 2}); ok('换成平摊：按去向停掉，规则留着', sp()['mode'] == 'share' and sp()['share']['mode'] == 2 and rp()['on'] is False and rp()['made'], sp())
    split('mode', {'mode': 'kind'}); ok('换回按去向：平摊关掉，设置还是原来的', until(lambda: site('chatgpt.com') == C42, 40) and sp()['mode'] == 'kind' and req('/lan')['balance']['mode'] == 0 and site('www.google.com') == C5, sp())
    req('/lan/balance', {'mode': 1}); idle(); ok('旧版 App 打开智能分流：也只留一种', sp()['mode'] == 'share' and not rp()['on']); split('mode', {'mode': 'none'}); ok('不分流', sp()['mode'] == 'none' and until(lambda: rp()['state'] == 'off')); split('mode', {'mode': 'kind'}); until(lambda: rp()['state'] == 'on')
    # a choice by hand in a group outlives its card's absence
    go('pick', {'group': '国内', 'name': 'DIRECT'}); json.dump({"zte_mwan2": "w0", "zte_mwan4": None, "zte_mwan3": "w2"}, open(UP, 'w')); time.sleep(6); json.dump({"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": "w2"}, open(UP, 'w')); time.sleep(6); idle()
    ok('手动选的，卡断过一次还在；分流页看到的一样', kind('cn')['to'] == '' and kind('cn')['now'] == 'direct', kind('cn')); go('pick', {'group': '国内', 'name': '走4G1'}); ok('选回来', kind('cn')['to'] == '4G1' and kind('cn')['now'] == '4G1', kind('cn'))
    r = go('old', {}); ok('以前的规则能换回来', [q['value'] for q in r['rules']] == ['mine.test', ''] and r['on'] and sp()['old'], r.get('rules')); r = go('old', {}); ok('再换回现在的', r['rules'][0]['value'] == '海外 AI' and until(lambda: site('chatgpt.com') == C42, 30), r.get('rules'))
    # rules of one's own
    s = go('rule', {'index': -1, 'rule': {'type': 'DOMAIN-SUFFIX', 'value': 'google.com', 'to': '4G1'}})
    ok('加一条规则：放在兜底前面', s['rules'][-2]['value'] == 'google.com' and until(lambda: site('www.google.com') == C41, 20), [s.get('rules'), site('www.google.com')])
    n = len(s['rules']) - 2
    s = go('rule', {'index': n, 'off': True}); ok('停用这条：回到 5G', s['rules'][n]['off'] and until(lambda: site('www.google.com') == C5, 20))
    s = go('rule', {'index': n, 'off': False}); s = go('rule', {'index': n, 'move': -1}); ok('上移一条', s['rules'][n - 1]['value'] == 'google.com')
    s = go('rule', {'index': n - 1, 'del': True}); ok('删掉', all(r['value'] != 'google.com' for r in s['rules']) and until(lambda: site('www.google.com') == C5, 20))
    for b, why in (({'index': -1, 'rule': {'type': 'IP-CIDR', 'value': '1.2.3.4', 'to': '5G'}}, 'IP 段'), ({'index': -1, 'rule': {'type': 'DOMAIN', 'value': 'a.com', 'to': '无'}}, '去处'),
                   ({'index': -1, 'rule': {'type': 'USER-AGENT', 'value': 'x', 'to': '5G'}}, '类型'), ({'index': -1, 'rule': {'type': 'DOMAIN', 'value': 'a,b', 'to': '5G'}}, '逗号'),
                   ({'index': len(s['rules']) - 1, 'del': True}, '其余流量')):
        r = req('/proxy/rp/rule', b); ok('写错的不收：' + why, isinstance(r, dict) and r.get('ok') is False, r)
    k = len(rp()['rules'])
    r = go('rule', {'index': -1, 'rule': {'type': 'DOMAIN-REGEX', 'value': '([', 'to': '5G'}})
    ok('mihomo 不接受的规则：改回原来的，说明原因', len(rp()['rules']) == k and '已恢复原设置' in (r.get('job', {}).get('error', '') + r.get('error', '')) and site('www.baidu.com') == C41, r)
    # groups
    s = go('group', {'name': 'AI', 'group': {'name': 'AI 专用', 'type': 'select', 'use': ['4G2'], 'stop': True}})
    ok('改策略组名字：用到它的规则跟着改', any(gg['name'] == 'AI 专用' for gg in s['groups']) and s['rules'][0]['to'] == 'AI 专用' and site('chatgpt.com') == C42, s.get('rules', [])[:2])
    r = req('/proxy/rp/group', {'name': 'AI 专用', 'del': True}); ok('还在用的策略组无法删', r.get('ok') is False, r)
    r = req('/proxy/rp/group', {'name': '', 'group': {'name': '环', 'use': ['环']}}); ok('策略组不能包含自身', r.get('ok') is False, r)
    s = go('pick', {'group': '国内', 'name': 'DIRECT'}); ok('手动选择：国内改走照常', [gg for gg in s['groups'] if gg['name'] == '国内'][0]['now'] == 'DIRECT' and until(lambda: site('www.baidu.com') == C5, 20), [gg for gg in s.get('groups', [])])
    go('pick', {'group': '国内', 'name': '走4G1'})
    # what happened, and why
    for _ in range(3): site('www.google.com'); site('www.baidu.com')
    time.sleep(1); cs = req('/proxy/rp/conns')
    hit = [c for c in cs['conns'] if c['dst'].startswith('www.google.com')]
    ok('连接记录：哪台设备、去哪、哪条规则、走哪', hit and hit[0]['ip'] == '192.168.0.101' and hit[0]['rule'] == '第 %d 条：其余流量' % len(rp()['rules']) and hit[0]['via'] == '国外 → 5G', cs['conns'][:4])
    b = [c for c in cs['conns'] if c['dst'].startswith('www.baidu.com')]
    ok('国内的命中国内名单', b and '国内名单' in b[0]['rule'] and b[0]['via'] == '国内 → 4G1', b[:2])
    time.sleep(17); s = rp()
    ok('命中次数', s['rules'][-1]['hits'] >= 3 and [r for r in s['rules'] if r['value'] == '国内名单'][0]['hits'] >= 3, [(r['value'], r['hits']) for r in s['rules']])
    r = req('/proxy/rp/test', {'url': 'https://chatgpt.com/c/123'}); s = idle()
    ok('网址测试：AI 网址命中第 1 条，走 4G2', s['test']['index'] == 0 and s['test']['via'] == 'AI 专用 → 4G2', [r, s['test']])
    req('/proxy/rp/test', {'url': 'www.google.com'}); s = idle(); ok('网址测试：其他国外网址走兜底', s['test']['rule'].endswith('其余流量') and s['test']['via'] == '国外 → 5G', s['test'])
    ok('测试不算进连接记录', not any(c['ip'] == '127.0.0.1' for c in req('/proxy/rp/conns')['conns']))
    # lists from the web
    s = go('set', {'name': '', 'set': {'name': '我的名单', 'url': 'http://203.0.113.10/lists/my.list'}})
    ok('加规则集：网址的格式自己认', s['sets'][0]['format'] == 'text' and s['sets'][0]['behavior'] == 'classical', s.get('sets'))
    s = go('rule', {'index': -1, 'at': 0, 'rule': {'type': 'RULE-SET', 'value': '我的名单', 'to': '4G2'}})
    ok('规则集里的网址按它走', s['rules'][0]['value'] == '我的名单' and until(lambda: site('www.example.org') == C42, 30), [site('www.example.org'), s.get('error')])
    r = req('/proxy/rp/set', {'name': '我的名单', 'del': True}); ok('还在用的规则集无法删', r.get('ok') is False)
    # export, import
    ex = req('/proxy/rp/export')['text']
    ok('导出成文本', '[Rule]' in ex and 'FINAL,国外' in ex and 'AI 专用 = select,4G2,stop=true' in ex and 'set = 我的名单,http://203.0.113.10/lists/my.list' in ex, ex)
    conf = '''[General]
bypass-system = true
[Rule]
DOMAIN-SUFFIX,bilibili.com,REJECT
DOMAIN-KEYWORD,baidu,国内组
USER-AGENT,MicroMessenger*,DIRECT
PROCESS-NAME,Telegram,PROXY
RULE-SET,http://203.0.113.10/lists/my.list,外网
GEOIP,CN,国内组
FINAL,外网
[Proxy Group]
国内组 = select,4G1,DIRECT
外网 = fallback,5G,4G2,JP 01,url=http://www.gstatic.com/generate_204
[URL Rewrite]
^http://a.com http://b.com 302
'''
    open(T + '/sr.json', 'w').write(json.dumps({'text': conf}))
    pv = req('/proxy/rp/import', raw=T + '/sr.json')
    p = pv.get('preview', {})
    ok('导入小火箭配置：先看会变成什么', p.get('rules') == 5 and p.get('groups') == 2 and p.get('sets') == 1 and p.get('final') == '外网' and all(any(s_['line'].startswith(w) for s_ in p['skipped']) for w in ('USER-AGENT', 'PROCESS-NAME', '[URL Rewrite]')) and '不支持' in [s_ for s_ in p['skipped'] if s_['line'].startswith('PROCESS')][0]['why'] and rp()['rules'][0]['value'] == '我的名单', p or pv)
    open(T + '/sr.json', 'w').write(json.dumps({'text': conf, 'apply': True}))
    r = req('/proxy/rp/import', raw=T + '/sr.json'); s = idle()
    ok('导入后生效', [rr['type'] for rr in s['rules']] == ['DOMAIN-SUFFIX', 'DOMAIN-KEYWORD', 'RULE-SET', 'GEOIP', 'FINAL'] and until(lambda: site('www.bilibili.com', 4) == '', 20) and site('www.baidu.com') == C41 and site('www.example.org') == C5, [r, s.get('rules'), site('www.example.org')])
    yml = '''port: 7890
proxies:
  - {name: a, type: ss, server: 1.2.3.4, port: 1, cipher: aes-128-gcm, password: x}
proxy-groups:
  - name: Proxy
    type: select
    proxies: [a, DIRECT]
  - {name: CN, type: select, proxies: [DIRECT]}
rule-providers:
  mine:
    type: http
    behavior: classical
    url: "http://203.0.113.10/lists/my.list"
    path: ./r/mine.yaml
    interval: 7200
rules:
  - RULE-SET,mine,Proxy
  - DOMAIN-SUFFIX,google.com,CN  # comment
  - IP-CIDR,8.8.8.8/32,Proxy,no-resolve
  - MATCH,Proxy
'''
    open(T + '/cl.json', 'w').write(json.dumps({'text': yml}))
    p = req('/proxy/rp/import', raw=T + '/cl.json').get('preview', {})
    ok('导入 Clash 配置', p.get('rules') == 4 and p.get('groups') == 2 and p.get('sets') == 1 and p.get('final') == 'Proxy', p)
    open(T + '/ex.json', 'w').write(json.dumps({'text': ex, 'apply': True}))
    req('/proxy/rp/import', raw=T + '/ex.json'); s = idle()
    ok('导出的再导入回来一样', req('/proxy/rp/export')['text'] == ex and until(lambda: site('chatgpt.com') == C42, 20), req('/proxy/rp/export')['text'])
    # nodes: the proxy on, the nodes reached by a card of one's choosing
    r = req('/proxy/add', {'text': 'http://203.0.113.10/sub'})
    s = go('via', {'via': ['4G2', '4G1']})
    ok('节点经由：存下来', s['via'] == ['4G2', '4G1'], s)
    r2 = req('/proxy/on', {'on': True}); s = idle(120); ps = req('/proxy')
    ok('打开代理', ps['on'] and len(ps['nodes']) == 2, [r, r2, ps.get('error'), ps.get('nodes'), ps.get('subs')])
    s = go('group', {'name': '', 'group': {'name': '日本', 'type': 'select', 'nodes': 'JP'}})
    s = go('rule', {'index': -1, 'at': 0, 'rule': {'type': 'DOMAIN', 'value': 'x.test', 'to': '日本'}})
    before = [int(l.split()[0]) for l in x('iptables -nvxL OUTPUT', 'rp-rt').splitlines() if '198.51.100.5' in l]
    ok('走节点：网站看到的是节点的地址', until(lambda: site('x.test') == VPS, 40), [r, site('x.test'), s.get('error'), open('/tmp/topflow-mihomo.log').read()[-600:]])
    after = [int(l.split()[0]) for l in x('iptables -nvxL OUTPUT', 'rp-rt').splitlines() if '198.51.100.5' in l]
    ok('节点的连接从 4G2 出去', after[2] > before[2] and after[0] == before[0], [before, after])
    gg = [g_ for g_ in rp()['groups'] if g_['name'] == '日本'][0]; ok('节点筛选：只有日本的', gg['options'] == ['JP 01'], gg)
    # the web admin looks out by one way, by the rules, or by the node (link/src/admin.c)
    web = lambda way, u: req('/admin/fetch', {'way': way, 'url': u, 'secs': 8})
    w = [web(i, 'http://203.0.113.10/') for i in (0, 1, 2, 3)]
    ok('后台检测：从指定的卡和节点出去', [q.get('body') for q in w] == [C5, C41, C42, VPS], w)
    w = web(4, 'http://chatgpt.com/'); ok('后台检测：按规则走，说得出命中哪条、走了哪里', w.get('body') == C42 and '第 ' in w.get('rule', '') and w.get('via', '').endswith('4G2'), w)
    req('/admin/batch', {'ways': [0, 3, 4], 'urls': ['http://203.0.113.10/204', 'http://www.google.com/']}); until(lambda: not req('/admin/batch')['running'], 40); b = req('/admin/batch')
    ok('后台检测：一批一起测', b['done'] == 6 and [q for q in b['list'] if q['w'] == 4 and 'google' in q['u']][0].get('via', '').endswith('5G') and all(q['http'] == 204 for q in b['list'] if '204' in q['u']), b)
    b = json.dumps(req('/admin/core'), ensure_ascii=False); ok('后台看配置：没有节点密码、订阅地址和控制密钥', 'proxy-groups' in b and not any(q in b for q in ('pw1234', '198.51.100.5', '/sub', json.load(open(H + '/proxy/config.yaml')).get('secret') or '-')), b[:900])
    b = req('/admin/routes'); ok('后台看路由：规则和链都在', '\n90:' in b['rules'] and 'default' in b['tables']['5252'] and b['rp_filter'], b)
    b = req('/admin/dns'); ok('后台看 DNS：分流核心在回答', [q for q in b['steps'] if q['id'] == 'core'][0]['ms'] >= 0, b)
    b = req('/admin/sys'); ok('后台看服务：mihomo 在运行', [q for q in b['services'] if q['id'] == 'mihomo'][0]['count'] >= 1, b['services'])
    req('/proxy/mode', {'mode': 'global'}); idle(); ok('全局代理盖住分流时，分流页说得出来', sp()['over'] == 'global' and until(lambda: site('chatgpt.com') == VPS, 20), [sp()['over'], site('chatgpt.com')])
    split('mode', {'mode': 'kind'}); ok('点回按去向就恢复', sp()['over'] == '' and until(lambda: site('chatgpt.com') == C42, 20), sp()['over'])
    split('device', {'mac': M, 'to': 'node:US 01'}); ok('该设备固定使用一个节点', until(lambda: site('www.google.com') == VPS, 30) and dev()[0]['to'] == 'node:US 01', [dev(), site('www.google.com')]); split('device', {'mac': M, 'to': ''}); ok('改回来', until(lambda: site('www.google.com') == C5, 30) and dev() == [])
    split('to', {'id': 'intl', 'to': 'proxy'}); ok('国外走节点', until(lambda: site('www.google.com') == VPS, 30) and kind('intl')['to'] == 'proxy' and site('chatgpt.com') == C42, [kind('intl'), site('www.google.com')]); split('to', {'id': 'intl', 'to': '5G'})
    req('/proxy/on', {'on': False}); s = idle()
    ok('代理关掉：用到节点的规则先跳过，其他照常', s['state'] == 'on' and until(lambda: site('x.test') == C5, 30) and site('chatgpt.com') == C42, [site('x.test'), s.get('error')])
    # the service goes and comes back
    link.terminate(); link.wait(); ok('服务退出时分流不断', site('chatgpt.com') == C42)
    link = bg([LINKD], 'rp-rt', ENV, 'linkd'); time.sleep(3)
    ok('服务回来后接着管', rp()['state'] == 'on' and until(lambda: site('www.baidu.com') == C41, 20))
    s = go('on', {'on': False})
    ok('关掉分流：mihomo 停，路由清掉', s['state'] == 'off' and until(lambda: x(['curl', '-s', '-m', '5', '--noproxy', '*', 'http://203.0.113.10/'], 'rp-c1', check=False).strip() == C5, 20) and 'TFPROXY' not in x('iptables -t nat -S', 'rp-rt') and not any(l.startswith(('9', '8')) for l in x('ip rule', 'rp-rt').splitlines()), [s.get('state'), site('www.google.com'), x('iptables -t nat -S', 'rp-rt'), x('ip rule', 'rp-rt')])
    s = go('on', {'on': True}); ok('再打开：还是原来的规则', s['state'] == 'on' and s['rules'][1]['value'] == '我的名单' and any(r['to'] == 'AI 专用' for r in s['rules']), s.get('rules', [])[:3])
    go('on', {'on': False})
    # 不分流 with the proxy on: the card chosen for the nodes still counts, and /proxy says which card they really use
    out = lambda: req('/proxy').get('out', {})
    by = lambda: [int(l.split()[0]) for l in x('iptables -nvxL OUTPUT', 'rp-rt').splitlines() if '198.51.100.5' in l]
    def leaves():
        b = by(); t = site('www.google.com'); a = by(); return [t == VPS] + [q > w for q, w in zip(a, b)]
    def choose(v): r_ = req('/proxy/out', {'via': v}); idle(); return r_
    link.terminate(); link.wait(); os.remove(H + '/proxy/rules.json'); link = bg([LINKD], 'rp-rt', ENV, 'linkd'); time.sleep(3)     # a device on which 分流 was never set
    ok('从没设过分流', rp()['made'] is False and rp()['via'] == [], rp()); req('/proxy/mode', {'mode': 'global'}); idle(); req('/proxy/on', {'on': True}); idle(120)
    ok('不分流、没选过：节点走默认的卡 1，也这样说', rp()['on'] is False and until(lambda: leaves() == [True, True, False, False], 40) and until(lambda: (out()['via'], out()['now'], out()['usual']) == ([], '5G', '5G'), 10), [leaves(), out()])
    r = choose(['4G2']); ok('不分流、选卡 3：节点的连接从卡 3 出去', until(lambda: leaves() == [True, False, False, True], 40) and until(lambda: (out()['via'], out()['now'], out()['usual']) == (['4G2'], '4G2', '5G'), 10), [r, leaves(), out()])
    KEEP = T + '/keep.py'; open(KEEP, 'w').write('import socket,sys,time\ns=socket.create_connection(("203.0.113.10",80),10); s.settimeout(40); s.send(b"GET / HTTP/1.1\\r\\n"); print("open",flush=True); t=time.time()\ntry: d=s.recv(9)\nexcept socket.timeout: d=b"-"\nexcept OSError: d=b""\nprint("ended" if not d else "still",round(time.time()-t))\n')
    kp = subprocess.Popen(['ip', 'netns', 'exec', 'rp-c1', sys.executable, KEEP], stdout=subprocess.PIPE, text=True); kp.stdout.readline(); time.sleep(1.5)
    r = choose(['4G1', '4G2']); kr = kp.communicate()[0].strip(); ok('换卡时，开着的节点连接重连到新的卡', kr.startswith('ended') and int(kr.split()[1]) < 30, kr); ok('换成卡 2', until(lambda: leaves() == [True, False, True, False], 40) and until(lambda: out()['now'] == '4G1', 10), [r, leaves(), out()])
    x('ip link set w1 down', 'rp-rt'); json.dump({"zte_mwan2": "w0", "zte_mwan3": "w2"}, open(UP, 'w'))
    ok('卡 2 断了：换到备选的卡 3，也这样说', until(lambda: leaves() == [True, False, False, True], 60) and until(lambda: out()['now'] == '4G2' and out()['up'] == [True, False, True], 20), [leaves(), out()])
    x('ip link set w1 up', 'rp-rt'); x('ip route replace default via 10.61.0.1 dev w1 table 5281', 'rp-rt', check=False); json.dump({"zte_mwan2": "w0", "zte_mwan4": "w1", "zte_mwan3": "w2"}, open(UP, 'w'))
    ok('卡 2 回来了：换回卡 2', until(lambda: leaves() == [True, False, True, False], 90) and until(lambda: out()['now'] == '4G1', 20), [leaves(), out()])
    choose([]); ok('恢复默认', until(lambda: leaves() == [True, True, False, False], 40) and until(lambda: out()['now'] == '5G' and out()['via'] == [], 10), [leaves(), out()])
    ok('乱写的卡不收', req('/proxy/out', {'via': ['wifi']}).get('ok') is False and out()['via'] == [], out())
    req('/proxy/on', {'on': False}); idle(); ok('代理关了：说的是打开后会走的卡', until(lambda: out()['now'] == '5G', 10), out())
    e = open(T + '/linkd.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
except Exception:
    import traceback; traceback.print_exc(); bad += 1
finally:
    if bad: print('--- linkd.log', open(f'{T}/linkd.log').read()[-2500:] if os.path.exists(f'{T}/linkd.log') else '')
    clean(); shutil.rmtree(T, ignore_errors=True)
    subprocess.run(['pkill', '-f', '/root/work/mihomo-arm64'], capture_output=True)
print('失败', bad); sys.exit(bool(bad))
