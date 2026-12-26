#!/usr/bin/env python3
"""从外网一侧（运营商、酒店 Wi-Fi、4G 模块后面）能不能连到设备。guard_lab.py LINKD [旧版 LINKD]
root，Linux，iproute2 iptables。给了旧版就只看旧版：应当有很多处“失败”，那就是漏洞的样子。约 1 分钟。
系统没有 IPv6 时只核对 ip6tables 里的规则。"""
import http.client, json, os, shutil, subprocess, sys, tempfile, time
LINKD = os.path.abspath(sys.argv[-1]); T = tempfile.mkdtemp(prefix='guard-'); bad = 0; V6 = os.path.exists('/proc/net/if_inet6'); NS = ['gu-rt', 'gu-net', 'gu-mod', 'gu-pc']; P = []
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:600], flush=True)
def x(c, ns=None, check=True):
    if not V6 and isinstance(c, str) and ':' in c and c.startswith('ip ') or c == 'ip -6 route add default via 2001:db8::1' and not V6: return ''
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=40)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None): p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), stdout=open(T + '/log', 'a'), stderr=subprocess.STDOUT); P.append(p); return p
def clean():
    for p in P: p.kill()
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split(): subprocess.run(['kill', '-9', pid])
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True)
SERVE = '''
import os, socket, sys, threading
F, A = (10, '::') if os.path.exists('/proc/net/if_inet6') else (2, '0.0.0.0')
def tcp(p):
    s = socket.socket(F); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); F == 10 and s.setsockopt(41, 26, 0); s.bind((A, p)); s.listen()
    while 1: c, a = s.accept(); c.sendall(b'hi'); c.close()
def udp(p):
    s = socket.socket(F, socket.SOCK_DGRAM); F == 10 and s.setsockopt(41, 26, 0); s.bind((A, p))
    while 1: b, a = s.recvfrom(99); s.sendto(b, a)
for p in sys.argv[1:]: threading.Thread(target=udp if p[0] == 'u' else tcp, args=(int(p.strip('u')),)).start()
'''
ASK = '''
import socket, sys
h, p, src = sys.argv[1], sys.argv[2], sys.argv[3]; f = socket.AF_INET6 if ':' in h else socket.AF_INET; u = p[0] == 'u'
s = socket.socket(f, socket.SOCK_DGRAM if u else socket.SOCK_STREAM); s.settimeout(1.5)
if src != '-': s.bind((src, 0))
try:
    s.connect((h, int(p.strip('u'))))
    if u or p == '9470': s.send(b'GET /dev HTTP/1.1\\r\\nHost: 192.168.0.1\\r\\n\\r\\n')
    print('open' if s.recv(9) else 'shut')
except OSError as e: print('shut')
'''
def reach(ns, h, p, src='-'): return x(['python3', '-c', ASK, h, str(p), src], ns).strip() == 'open'
clean()
try:
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    for a, b, n in (('rmnet0', 'e0', 'gu-net'), ('V3E1net0', 'm0', 'gu-mod'), ('lan0', 'e0', 'gu-pc')):
        x(f'ip link add {a} netns gu-rt type veth peer name {b} netns {n}'); x(f'ip link set {a} up', 'gu-rt'); x(f'ip link set {b} up', n)
    for c in ('ip link add br-lan type bridge', 'ip link set lan0 master br-lan', 'ip link set br-lan up', 'ip addr add 192.168.0.1/24 dev br-lan', 'ip addr add fd00::1/64 dev br-lan nodad',
              'ip addr add 10.50.0.2/24 dev rmnet0', 'ip addr add 2001:db8::2/64 dev rmnet0 nodad', 'ip addr add 192.168.56.100/24 dev V3E1net0', 'ip route add default via 10.50.0.1', 'ip -6 route add default via 2001:db8::1', 'ip route add default via 192.168.56.1 table 101',
              'sysctl -qw net.ipv4.ip_forward=1 net.ipv4.conf.all.rp_filter=0 net.ipv4.conf.V3E1net0.rp_filter=0', 'iptables -t nat -A PREROUTING -i rmnet0 -p tcp --dport 8080 -j DNAT --to-destination 192.168.0.9:8080'): x(c, 'gu-rt')
    for c in ('ip addr add 10.50.0.1/24 dev e0', 'ip addr add 2001:db8::1/64 dev e0 nodad', 'ip route add 192.168.0.0/24 via 10.50.0.2'): x(c, 'gu-net')
    for c in ('ip addr add 192.168.56.1/24 dev m0', 'ip addr add 100.64.9.9/32 dev lo'): x(c, 'gu-mod')
    x('ip route add 100.64.9.9 via 192.168.56.1', 'gu-rt')
    for c in ('ip addr add 192.168.0.9/24 dev e0', 'ip addr add fd00::9/64 dev e0 nodad', 'ip route add default via 192.168.0.1'): x(c, 'gu-pc')
    bg(['python3', '-c', SERVE, '22', '80', '5555', 'u53'], 'gu-rt'); bg(['python3', '-c', SERVE, '443', 'u53'], 'gu-net'); bg(['python3', '-c', SERVE, '8080'], 'gu-pc'); time.sleep(.7)
    ok('防护没开时外网确实连得到（测试本身有效）', reach('gu-net', '10.50.0.2', 22) and (not V6 or reach('gu-net', '2001:db8::2', 22)))
    os.mkdir(T + '/home'); L = bg([LINKD, '9470'], 'gu-rt', {'LINK_HOME': T + '/home', 'LINK_DIR': T, 'LINK_QMI_DIR': T, 'GUARD_ON': '1'}); time.sleep(3)
    for h, w in (('10.50.0.2', 'IPv4'), ('2001:db8::2', 'IPv6'), ('192.168.0.1', '局域网地址，从外网绕过来')):
        if ':' in h and not V6: continue
        for p, m in ((22, 'SSH'), (80, '原厂网页'), (5555, '网络 ADB'), ('u53', 'DNS')): ok(f'外网连不到 {m}（{w}）', not reach('gu-net', h, p))
    ok('外网连不到 TopFlow', not reach('gu-net', '10.50.0.2', 9470) and not reach('gu-net', '192.168.0.1', 9470))
    ok('4G 模块后面的外网连不到', not reach('gu-mod', '192.168.56.100', 22, '100.64.9.9'))
    ok('4G 模块自己照常', reach('gu-mod', '192.168.56.100', 80))
    for p in (22, 80, 'u53', 9470): ok(f'局域网照常 {p}', reach('gu-pc', '192.168.0.1', p))
    ok('局域网 IPv6 照常', not V6 or reach('gu-pc', 'fd00::1', 80))
    ok('设备自己上网照常', all(reach('gu-rt', h, p) for h in ('10.50.0.1', '2001:db8::1')[:1 + V6] for p in (443, 'u53')))
    ok('外网能 ping 通', '1 received' in x('ping -c1 -W2 10.50.0.2', 'gu-net', 0) and (not V6 or '1 received' in x('ping -c1 -W2 2001:db8::2', 'gu-net', 0)))
    r6 = x('ip6tables -S', 'gu-rt'); ok('IPv6 的规则在', '-A INPUT -j TFWAN' in r6 and '-A TFWAN -i rmnet0 -p tcp' in r6, r6)
    ok('端口转发照常', reach('gu-net', '10.50.0.2', 8080))
    # 只去掉挂钩，看自己的那道门：同一个酒店网络里的人
    x('iptables -D INPUT -j TFWAN', 'gu-rt', 0); ok('没有防火墙时，TopFlow 也不理同一外网网段的人', not reach('gu-net', '10.50.0.2', 9470))
    x('iptables -F INPUT', 'gu-rt'); x('iptables -I INPUT 1 -j ACCEPT', 'gu-rt'); x('ip6tables -F INPUT', 'gu-rt')
    x('ip link add wlan9 netns gu-rt type veth peer name w9 netns gu-net'); [x(c, 'gu-rt') for c in ('ip link set wlan9 up', 'ip addr add 172.20.0.2/24 dev wlan9', 'ip route add default via 172.20.0.1 metric 9')]; [x(c, 'gu-net') for c in ('ip link set w9 up', 'ip addr add 172.20.0.1/24 dev w9')]
    time.sleep(24)
    ok('原厂防火墙重载后补上，而且排在最前', not reach('gu-net', '10.50.0.2', 22) and '-A INPUT -j TFWAN' in x('ip6tables -S', 'gu-rt'), x('iptables -S INPUT', 'gu-rt'))
    ok('新接入的外网（酒店 Wi-Fi）也算', not reach('gu-net', '172.20.0.2', 22) and not reach('gu-net', '172.20.0.2', 9470), x('iptables -S TFWAN', 'gu-rt', 0))
    ok('挂钩只有一个', x('iptables -S INPUT', 'gu-rt').count('TFWAN') == 1, x('iptables -S INPUT', 'gu-rt'))
    L.terminate(); time.sleep(1); s = open(T + '/log').read(); ok('没有内存错误', 'ERROR' not in s and 'runtime error' not in s, s[-900:])
finally: clean(); shutil.rmtree(T, ignore_errors=True)
print('失败', bad); sys.exit(bad > 0)
