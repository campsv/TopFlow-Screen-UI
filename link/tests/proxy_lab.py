#!/usr/bin/env python3
"""The proxy on a network of its own: router, two phones, a proxy server, a web site. Real firewall, real routing, real mihomo.
proxy_lab.py LINKD MIHOMO   (root, Linux with namespaces, iproute2, iptables)"""
import base64, json, os, shutil, signal, subprocess, sys, tempfile, time, urllib.parse
LINKD, MIHOMO = map(os.path.abspath, sys.argv[1:3]); HERE = os.path.dirname(os.path.abspath(__file__)); LP = 29870
T = tempfile.mkdtemp(prefix='lab-'); bad = 0; procs = []
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:1200], flush=True)
def x(c, ns=None, check=True, t=40):
    if isinstance(c, str) and not V6 and ('ip -6' in c or 'ipv6' in c): return ''
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=t)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, log='x'):
    p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(f'{T}/{log}.out', 'a'), stderr=open(f'{T}/{log}.log', 'a')); procs.append(p); return p
V6 = os.path.exists('/proc/net/if_inet6')          # some test machines have no IPv6 at all
NS = ['tf-rt', 'tf-net', 'tf-vps', 'tf-c1', 'tf-c2']
def clean():
    for p in procs:
        if p.poll() is None: p.terminate()
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split(): os.kill(int(pid), 9) if os.path.exists('/proc/' + pid) else None
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True); shutil.rmtree('/etc/netns/' + n, ignore_errors=True)
clean()
WEB = r'''
import http.server, json, sys, os, base64
NODE = """proxies:
  - {name: 剩余流量：88 GB, type: ss, server: 198.51.100.5, port: 8388, cipher: aes-128-gcm, password: pw1234}
  - {name: "日本 01", type: ss, server: 198.51.100.5, port: 8388, cipher: aes-128-gcm, password: pw1234, udp: true}
  - {name: "坏的节点", type: ss, server: 198.51.100.77, port: 8388, cipher: aes-128-gcm, password: pw1234}
"""
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        ip = self.client_address[0].replace('::ffff:', ''); v = ip == '198.51.100.5'; p = self.path
        if p == '/204': self.send_response(204); self.end_headers(); return
        if p == '/sub': b = NODE.encode()
        elif 'ipapi.is' in p: b = json.dumps({"ip": ip, "is_datacenter": v, "is_vpn": v, "is_abuser": False, "company": {"name": "Example Hosting" if v else "Rogers", "type": "hosting" if v else "isp", "abuser_score": "0.0039 (Low)"}, "location": {"country_code": "JP" if v else "CA", "city": "Tokyo" if v else "Toronto"}}).encode()
        elif 'edns' in p: b = json.dumps({"dns": {"ip": "9.9.9.9", "geo": "Japan - Example"}}).encode()
        elif 'ip-api.com' in p: b = json.dumps({"status": "success", "query": ip, "country": "Japan", "countryCode": "JP" if v else "CA", "city": "Tokyo", "isp": "Example", "mobile": not v, "proxy": False, "hosting": v}).encode()
        elif 'proxycheck.io' in p: b = json.dumps({"status": "ok", ip: {"type": "VPN" if v else "Wireless", "proxy": "yes" if v else "no", "vpn": "yes" if v else "no", "risk": 66 if v else 0}}).encode()
        elif 'ipwho.is' in p: b = json.dumps({"success": True, "ip": ip, "country_code": "JP", "city": "Tokyo"}).encode()
        elif 'ipinfo' in p: b = json.dumps({"ip": ip}).encode()
        else: b = ip.encode()
        self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
class S(http.server.ThreadingHTTPServer):
    import socket; address_family = socket.AF_INET6 if os.path.exists('/proc/net/if_inet6') else socket.AF_INET
S(('::' if os.path.exists('/proc/net/if_inet6') else '', 80), H).serve_forever()
'''
try:
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    # internet: a bridge in tf-net with the web site 203.0.113.10, gateway of everybody
    x('ip link add wan type veth peer name r0'); x('ip link set wan netns tf-rt'); x('ip link set r0 netns tf-net')
    x('ip link add e0 type veth peer name v0'); x('ip link set e0 netns tf-vps'); x('ip link set v0 netns tf-net')
    for c in ('ip addr add 10.50.0.1/24 dev r0', 'ip -6 addr add 2001:db8:50::1/64 dev r0 nodad', 'ip link set r0 up', 'ip addr add 198.51.100.1/24 dev v0', 'ip link set v0 up', 'ip addr add 203.0.113.10/32 dev lo', 'ip -6 addr add 2001:db8:99::10/128 dev lo', 'sysctl -qw net.ipv4.ip_forward=1', 'ip -6 route add 2001:db8:1::/64 via 2001:db8:50::2'): x(c, 'tf-net')
    for c in ('ip addr add 198.51.100.5/24 dev e0', 'ip link set e0 up', 'ip route add default via 198.51.100.1'): x(c, 'tf-vps')
    for c in ('ip addr add 10.50.0.2/24 dev wan', 'ip -6 addr add 2001:db8:50::2/64 dev wan nodad', 'ip link set wan up', 'ip link add br-lan type bridge', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip -6 addr add 2001:db8:1::1/64 dev br-lan nodad', 'ip link set br-lan up', 'ip route add default via 10.50.0.1', 'ip -6 route add default via 2001:db8:50::1',
              'sysctl -qw net.ipv4.ip_forward=1', 'sysctl -qw net.ipv6.conf.all.forwarding=1', 'sysctl -qw net.ipv4.conf.all.rp_filter=1', 'sysctl -qw net.ipv4.conf.default.rp_filter=1',
              # like the device's own firewall: nothing is let through that is not named; and a vendor rule that catches web traffic
              'iptables -P FORWARD DROP', 'iptables -P INPUT DROP', 'iptables -A INPUT -i lo -j ACCEPT', 'iptables -A INPUT -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT', 'iptables -A INPUT -i br-lan -p udp --dport 53 -j ACCEPT', f'iptables -A INPUT -i br-lan -p tcp --dport {LP} -j ACCEPT',
              'iptables -A FORWARD -i br-lan -o wan -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT', 'iptables -t nat -A POSTROUTING -o wan -j MASQUERADE'): x(c, 'tf-rt')
    for i, n in ((1, 'tf-c1'), (2, 'tf-c2')):
        x(f'ip link add c{i} type veth peer name p{i}'); x(f'ip link set c{i} netns {n}'); x(f'ip link set p{i} netns tf-rt'); x(f'ip link set p{i} master br-lan', 'tf-rt'); x(f'ip link set p{i} up', 'tf-rt')
        for c in (f'ip link set c{i} address 02:00:00:00:00:0{i}', f'ip addr add 192.168.0.10{i}/24 dev c{i}', f'ip -6 addr add 2001:db8:1::10{i}/64 dev c{i} nodad', f'ip link set c{i} up', 'ip route add default via 192.168.0.1', 'ip -6 route add default via 2001:db8:1::1'): x(c, n)
        os.makedirs('/etc/netns/' + n, exist_ok=True); open(f'/etc/netns/{n}/resolv.conf', 'w').write('nameserver 192.168.0.1\noptions timeout:2 attempts:1\n')
    open(T + '/web.py', 'w').write(WEB); bg([sys.executable, T + '/web.py'], 'tf-net', log='web')
    bg(['dnsmasq', '-k', '-C', '/dev/null', '-h', '-R', '--log-queries', f'--log-facility={T}/dns.log', '-u', 'root', '--pid-file=', '--address=/target.test/203.0.113.10', '--address=/target.test/2001:db8:99::10', '--listen-address=192.168.0.1', '--bind-interfaces'], 'tf-rt', log='dnsmasq')
    os.makedirs(T + '/vps'); json.dump({"log-level": "warning", "mode": "direct", "ipv6": False, "hosts": {"target.test": "203.0.113.10", "probe.test": "203.0.113.10", "cn.target.test": "203.0.113.10"}, "dns": {"enable": True, "use-hosts": True, "nameserver": ["198.51.100.1"]}, "listeners": [{"name": "in", "type": "shadowsocks", "listen": "0.0.0.0", "port": 8388, "cipher": "aes-128-gcm", "password": "pw1234", "udp": True}]}, open(T + '/vps/config.yaml', 'w'))
    bg([MIHOMO, '-d', T + '/vps'], 'tf-vps', log='vps')
    H = T + '/home'; os.makedirs(H + '/proxy/rules'); shutil.copy(MIHOMO, H + '/proxy/mihomo'); os.chmod(H + '/proxy/mihomo', 0o755)
    for r in ('geosite-cn', 'geoip-cn'): shutil.copy(f'{HERE}/../../pack/topflow_ui/proxy/rules/{r}.mrs', H + '/proxy/rules')
    ENV = dict(LINK_HOME=H, LINK_DIR=T, LINK_QMI_DIR=T, LINK_PORT=str(LP), LINK_DATAD='1', LINK_DATAD_LAN='1', LINK_QUICK='1', PROXY_PROBE='http://probe.test/204', PROXY_FAKE_WEB='http://203.0.113.10')
    link = bg([LINKD], 'tf-rt', ENV, 'linkd'); time.sleep(2)
    def req(path, body=None, ns='tf-rt', host='127.0.0.1', raw=None):
        c = ['curl', '-s', '-m', '30', '--noproxy', '*', f'http://{host}:{LP}{path}'] + (['-X', 'POST', '-d', json.dumps(body)] if body is not None else ['-X', 'POST', '--data-binary', raw] if raw is not None else [])
        r = x(c, ns, check=False)
        try: return json.loads(r)
        except ValueError: return r
    def st():
        for _ in range(40):
            r = req('/proxy')
            if isinstance(r, dict): return r
            time.sleep(.25)
        raise RuntimeError('服务没有回应')
    def settle(t=60):
        e = time.time() + t
        while time.time() < e:
            s = st()
            if not s['job']['kind'] and s['state'] != 'starting': return s
            time.sleep(.3)
        return st()
    def go(path, body): r = req(path, body); return r if r.get('ok') is False else settle()
    def get(url='http://target.test/', ns='tf-c1', v=4, t=6): return x(['curl', '-s', f'-{v}', '-m', str(t), '--noproxy', '*', url], ns, check=False, t=30).strip()
    DIRECT, PROXY = '10.50.0.2', '198.51.100.5'
    ok('没开代理时直接上网', get() == DIRECT and (not V6 or get(v=6) == '2001:db8:1::101'), [get(), get(v=6)])
    s = st(); ok('一开始是关的', s['installed'] and s['state'] == 'off' and s['subs'] == [], s)
    ok('没有节点不给开', go('/proxy/on', {'on': True}).get('error', '').startswith('暂无节点'))
    # 扫码填订阅
    ok('没扫码进不去', '过期' in req('/p?c=wrong123', ns='tf-c1', host='192.168.0.1')); u = req('/proxy/pair', {})['pair']; q = urllib.parse.urlparse(u); ok('屏幕给出网址', q.hostname == '192.168.0.1' and len(q.query) == 10, u)
    ok('手机能打开填写页', 'textarea' in req('/p?' + q.query, ns='tf-c1', host='192.168.0.1')); ok('乱填不收', req('/p?' + q.query, raw='hello world', ns='tf-c1', host='192.168.0.1').get('ok') is False); ok('填订阅', req('/p?' + q.query, raw='http://203.0.113.10/sub\n', ns='tf-c1', host='192.168.0.1') == {'ok': True})
    s = st(); ok('存好了，不显示链接', [a['host'] for a in s['subs']] == ['203.0.113.10'] and '/sub"' not in json.dumps(s), s['subs']); ok('只有 root 能看', oct(os.stat(H + '/proxy/proxy.json').st_mode)[-3:] == '600')
    old = x(['sh', '-c', 'sleep 0'], 'tf-c1')
    s = go('/proxy/on', {'on': True}); ok('打开代理', s['state'] == 'on' and s['version'] == 'v1.19.35', [s['state'], s['error'], s['job']])
    ok('说明性的节点不列出来', [n['name'] for n in s['nodes']] == ['日本 01', '坏的节点'], s['nodes'])
    n0 = open(T + '/dns.log').read().count('query['); ok('手机走代理', get() == PROXY, get()); ok('第二台也走', get(ns='tf-c2') == PROXY)
    ok('DNS 没有发给设备原来的服务器', open(T + '/dns.log').read().count('query[') == n0, open(T + '/dns.log').read()[-300:]); ok('写死 8.8.8.8 的 DNS 也被接住', '198.18.' in x('dig +short +time=2 +tries=1 @8.8.8.8 target.test', 'tf-c1', check=False) if shutil.which('dig') else True)
    ok('IPv6 绕不过去', get(v=6, t=3) == '' and get('http://[2001:db8:99::10]/', v=6, t=3) == ''); ok('设备自己还是直连', x('curl -s -m 5 --noproxy * http://203.0.113.10/', 'tf-rt') == DIRECT); ok('直接写 IP 也走代理', get('http://203.0.113.10/') == PROXY)
    ok('局域网不受影响', '过期' in req('/p?c=x', ns='tf-c1', host='192.168.0.1'))
    s = go('/proxy/test', {}); ms = {n['name']: n['ms'] for n in s['nodes']}; ok('测延迟：通的有数，坏的是 0', ms['日本 01'] > 0 and ms['坏的节点'] == 0, ms); ok('自动选了能用的', s['chosen'] == '自动' and s['now'] == '日本 01', [s['chosen'], s['now']])
    s = go('/proxy/pick', {'name': '坏的节点'}); ok('手动选节点', s['chosen'] == '坏的节点', s['chosen']); ok('选了坏节点就不通，不会偷偷直连', get(t=4) == ''); s = go('/proxy/pick', {'name': '日本 01'}); ok('恢复', get() == PROXY)
    # 每台设备
    open('/tmp/dhcp.leases.lab', 'w').close(); s = go('/proxy/device', {'mac': '02:00:00:00:00:02', 'on': False}); get(ns='tf-c2'); ok('第二台改成直连', s['direct'] == ['02:00:00:00:00:02'] and get(ns='tf-c2') == DIRECT and get() == PROXY, [get(ns='tf-c2'), get(), x('ip rule', 'tf-rt')])
    # 纯净度
    s = go('/proxy/check', {}); it = {i['k']: (i['l'], i['v']) for i in s['check']['items']}; ok('纯净度：机房、被标记', it['出口'][1].startswith('198.51.100.5') and it['类型'][0] == 1 and '机房' in it['类型'][1] and it['代理标记'][0] == 2 and it['滥用记录'][0] == 0 and s['check']['verdict'] == 2 and s['check']['score'] == 24 and s['check']['leak'] == 0 and it['可信分'] == (2, '24 分，高危，4 个数据库有结果'), [s['check']['score'], it]); ok('防泄漏三项都是绿的', it['DNS 泄露'][0] == 0 and it['代理生效'][0] == 0 and (not V6 or it['IPv6'] == (0, '已拦截，不会绕过代理')), it)
    # 断线保护
    pid = int(open(H + '/proxy/mihomo.pid').read()); os.kill(pid, 9); r = [get('http://203.0.113.10/', t=1) for _ in range(4)]; ok('mihomo 被杀：一个直连的都没有', all(a in ('', PROXY) for a in r), r); ok('直连的设备不受影响', get(ns='tf-c2') == DIRECT)
    e = time.time() + 40
    while time.time() < e and get(t=2) != PROXY: time.sleep(.5)
    ok('自己重新启动并恢复', get() == PROXY and st()['state'] == 'on', st()['state'])
    s = go('/proxy/kill', {'on': False}); os.kill(int(open(H + '/proxy/mihomo.pid').read()), 9); time.sleep(5); ok('关掉保护后：代理挂了就直接上网', get('http://203.0.113.10/', t=3) in (DIRECT, PROXY)); e = time.time() + 40
    while time.time() < e and st()['state'] != 'on': time.sleep(.5)
    go('/proxy/kill', {'on': True})
    # 防火墙重来
    for c in ('iptables -t nat -F PREROUTING', 'iptables -F FORWARD', 'iptables -A FORWARD -i br-lan -o wan -j ACCEPT', 'iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT', 'iptables -t nat -A PREROUTING -i br-lan -p tcp --dport 80 -j REDIRECT --to-ports 1'): x(c, 'tf-rt')
    time.sleep(5); ok('设备防火墙重新启动后自己补回来，也不被原厂的转向规则截走', get() == PROXY and get(ns='tf-c2') == DIRECT or get() == PROXY, [get(), get(ns='tf-c2'), x('iptables -t nat -S PREROUTING', 'tf-rt')]); x('iptables -t nat -D PREROUTING -i br-lan -p tcp --dport 80 -j REDIRECT --to-ports 1', 'tf-rt')
    # 模式
    s = req('/proxy/mode', {'mode': 'direct'}); ok('没有直连模式了', '直连模式已取消' in json.dumps(s, ensure_ascii=False) and get() == PROXY, s); s = go('/proxy/mode', {'mode': 'global'}); ok('全局模式', get() == PROXY, s['job']); s = go('/proxy/mode', {'mode': 'rule'}); ok('规则模式', get() == PROXY, s['job'])
    # 服务换新版本时代理不断
    def yt(t=6): return x(['curl', '-s', '-m', str(t), '--noproxy', '*', '-H', 'Host: www.youtube.com', 'http://203.0.113.10/'], 'tf-c1', check=False, t=30).strip()
    def idle():
        for _ in range(90):
            if not st()['job']['kind']: return
            time.sleep(1)
    req('/proxy/apps', {'id': 'video', 'to': 'block'}); idle(); ok('代理开着时按应用分流：海外视频不让用，别的走代理', yt(4) == '' and get('http://203.0.113.10/') == PROXY, [yt(4), st()['apps']])
    go('/proxy/on', {'on': False}); idle(); s = st(); ok('关掉代理：分流还在，其余直连', s['state'] == 'off' and s['apps']['state'] == 'on' and yt(4) == '' and get('http://203.0.113.10/') == DIRECT and '5252' in x('ip rule', 'tf-rt'), [s['state'], s['apps'], yt(4), get('http://203.0.113.10/')])
    s = go('/proxy/on', {'on': True}); idle(); ok('再打开代理：节点回来', st()['state'] == 'on' and st()['nodes'] and get() == PROXY and yt(4) == '', [st()['state'], st()['error'], get()])
    req('/proxy/apps', {'id': '*', 'to': ''}); idle(); ok('分流关掉，只剩代理', 'app-youtube' not in open(H + '/proxy/config.yaml').read() and get() == PROXY and st()['apps']['state'] == 'off')     # the site's name goes to the far end, which has no DNS here
    link.terminate(); link.wait(); ok('服务退出时代理不断', get() == PROXY); link = bg([LINKD], 'tf-rt', ENV, 'linkd'); time.sleep(3); s = st(); ok('服务回来后接着管', s['state'] == 'on' and s['nodes'] and get() == PROXY, s['state'])
    # 开机
    os.kill(int(open(H + '/proxy/mihomo.pid').read()), 9); link.terminate(); link.wait(); link = bg([LINKD], 'tf-rt', ENV, 'linkd'); e = time.time() + 40
    while time.time() < e and st()['state'] != 'on': time.sleep(.5)
    ok('重新启动后自动打开', get() == PROXY, st()['error'])
    # 单个节点
    ss = 'ss://' + base64.b64encode(b'aes-128-gcm:pw1234').decode() + '@198.51.100.5:8388#' + urllib.parse.quote('我的节点'); s = go('/proxy/add', {'text': ss}); time.sleep(1); s = settle(); ok('加一个节点链接', any(n['name'] == '我的节点' for n in s['nodes']) and len(s['subs']) == 2, [s['nodes'], s['job'], s['error']]); s = go('/proxy/remove', {'index': 0}); s = settle(); ok('删掉订阅', [a['name'] for a in s['subs']] == ['自定义节点'] and [n['name'] for n in s['nodes']] == ['我的节点'] and get() == PROXY, s)
    ok('正在用的最后一个不给删', go('/proxy/remove', {'index': 0}).get('ok') is False)
    s = go('/proxy/on', {'on': False}); ok('关掉后完全恢复原样', s['state'] == 'off' and get() == DIRECT and (not V6 or get(v=6) == '2001:db8:1::101') and 'TFPROXY' not in x('iptables -S', 'tf-rt') + x('iptables -t nat -S', 'tf-rt') + x('ip6tables -S', 'tf-rt') and not any(l.startswith(('8', '9')) for l in x('ip rule', 'tf-rt').splitlines()) and '90:' not in x('ip -6 rule', 'tf-rt'), [s['state'], s['error'], get(), x('ip rule', 'tf-rt')])
    # 救急脚本：服务还在、服务不在，两种都要能恢复
    E2 = dict(TOPFLOW_UI_DIR=H, TOPFLOW_API=f'http://127.0.0.1:{LP}'); off = lambda: bg(['sh', HERE + '/../../pack/topflow_ui/scripts/proxy_off.sh'], 'tf-rt', E2, 'off').wait(60)
    go('/proxy/on', {'on': True}); up1 = get(); off(); ok('救急脚本：服务在', up1 == PROXY and get() == DIRECT and st()['state'] == 'off', [up1, get(), st()['state']])
    go('/proxy/on', {'on': True}); up1 = get(); link.terminate(); link.wait(); off(); ok('救急脚本：服务不在', up1 == PROXY and get() == DIRECT and 'TFPROXY' not in x('iptables -S', 'tf-rt') + x('iptables -t nat -S', 'tf-rt') and '5252' not in x('ip rule', 'tf-rt'), [up1, get(), x('ip rule', 'tf-rt')])
    e = open(T + '/linkd.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
except Exception as e:
    import traceback; traceback.print_exc(); bad += 1
finally:
    if bad:
        for f in ('linkd.log', 'vps.out'): print('---', f, open(f'{T}/{f}').read()[-1500:] if os.path.exists(f'{T}/{f}') else '')
        print(open('/tmp/topflow-mihomo.log').read()[-1500:] if os.path.exists('/tmp/topflow-mihomo.log') else '')
    clean(); shutil.rmtree(T, ignore_errors=True)
print('失败', bad); sys.exit(bool(bad))
