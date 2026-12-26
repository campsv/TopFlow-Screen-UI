#!/usr/bin/env python3
"""设备上别处装来的 root 服务：认不认得出、说不说、能不能挡住（局域网直接连，和借 mihomo 绕回来连）。
service_lab.py LINKD   （root，Linux，iproute2 iptables；约 1 分钟。会在 /data 下建 tf-lab-* 再删掉）"""
import http.client, json, os, shutil, subprocess, sys, tempfile, time
LINKD = os.path.abspath(sys.argv[1]); T = tempfile.mkdtemp(prefix='svc-', dir='/var/lib'); bad = 0; NS = ['sv-rt', 'sv-pc']; P = []; MADE = not os.path.exists('/data'); F = '/data/tf-lab-hub'
def ok(n, c, e=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(e)[:700], flush=True)
def x(c, ns=None, check=True):
    r = subprocess.run((['ip', 'netns', 'exec', ns] if ns else []) + (c if isinstance(c, list) else c.split()), capture_output=True, text=True, timeout=40)
    if check and r.returncode: raise RuntimeError(f'{c}: {r.stderr}')
    return r.stdout
def bg(c, ns, env=None, cwd=None): p = subprocess.Popen(['ip', 'netns', 'exec', ns] + c, env=dict(os.environ, **(env or {})), cwd=cwd, stdout=open(T + '/log', 'a'), stderr=subprocess.STDOUT); P.append(p); return p
def clean():
    for p in P: p.kill()
    for n in NS:
        for pid in subprocess.run(['ip', 'netns', 'pids', n], capture_output=True, text=True).stdout.split(): subprocess.run(['kill', '-9', pid])
        subprocess.run(['ip', 'netns', 'del', n], capture_output=True)
SERVE = '''
import http.server, sys
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        self.rfile.read(int(self.headers.get('content-length') or 0)); b = b'{"id":"t","jsonrpc":"2.0","result":{"version":"1.37.0"}}'
        self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    do_POST = do_GET
http.server.ThreadingHTTPServer((sys.argv[1], int(sys.argv[2])), H).serve_forever()
'''
def call(m, path, body=None):
    s = f"import http.client,sys\nc=http.client.HTTPConnection('127.0.0.1',9470,timeout=40);c.request({m!r},{path!r},{json.dumps(body) if body is not None else None!r});r=c.getresponse();print(r.status);print(r.read().decode())"
    st, _, b = x(['python3', '-c', s], 'sv-rt').partition('\n'); return int(st), json.loads(b)
def reach(ns, h, p, gid=None): return x((['setpriv', f'--regid={gid}', '--clear-groups'] if gid else []) + ['python3', '-c', f"import socket\ntry:\n s=socket.create_connection(({h!r},{p}),2);print('open')\nexcept OSError: print('shut')"], ns).strip() == 'open'
clean()
try:
    os.makedirs(F); open(F + '/hub_server.py', 'w').write(SERVE); shutil.copy(sys.executable if not os.path.islink(sys.executable) else os.path.realpath(sys.executable), F + '/aria2c'); open(T + '/vendor.py', 'w').write(SERVE)
    for n in NS: x(f'ip netns add {n}'); x('ip link set lo up', n)
    x('ip link add br-lan netns sv-rt type veth peer name e0 netns sv-pc')
    for c in ('ip addr add 192.168.0.1/24 dev br-lan', 'ip link set br-lan up'): x(c, 'sv-rt')
    for c in ('ip addr add 192.168.0.9/24 dev e0', 'ip link set e0 up'): x(c, 'sv-pc')
    bg([F + '/aria2c', T + '/vendor.py', '0.0.0.0', '6800'], 'sv-rt', {'PYTHONHOME': sys.prefix}); bg(['python3', 'hub_server.py', '0.0.0.0', '8888'], 'sv-rt', cwd=F)
    bg(['python3', F + '/hub_server.py', '127.0.0.1', '7777'], 'sv-rt'); bg(['python3', T + '/vendor.py', '0.0.0.0', '8081'], 'sv-rt'); time.sleep(1)
    os.mkdir(T + '/home'); E = {'LINK_HOME': T + '/home', 'LINK_DIR': T, 'LINK_QMI_DIR': T, 'GUARD_ON': '1', 'GUARD_OURS': LINKD}; L = bg([LINKD, '9470'], 'sv-rt', E); time.sleep(5)
    st, g = call('GET', '/guard'); s = {v['port']: v for v in g['services']}
    ok('认出直接放在 /data 的程序，没密码也说', s.get(6800, {}).get('name') == 'aria2c' and s[6800]['open'] and s[6800]['root'], g)
    ok('认出用系统 python 跑的 /data 脚本，相对路径也认', s.get(8888, {}).get('name') == 'hub_server.py' and s[8888]['file'] == F + '/hub_server.py', g)
    ok('只听本机的不算，系统自己的和 TopFlow 不算', set(s) == {6800, 8888}, g)
    log = lambda: [e['text'] for e in call('GET', '/dev/log')[1]['log'] if '第三方' in e['text']]
    ok('设备记录各说一次', len(log()) == 2 and any('无需密码' in t and '6800' in t for t in log()), log())
    ok('没要求时不挡', reach('sv-pc', '192.168.0.1', 6800) and not any(v['blocked'] for v in s.values()) and 'TFSVC' not in x('iptables -S', 'sv-rt'))
    st, g = call('POST', '/guard/service', {'port': 6800, 'block': True}); ok('挡住 6800，立即生效', st == 200 and [v['blocked'] for v in g['services']] == [True, False] and not reach('sv-pc', '192.168.0.1', 6800), g)
    ok('别的端口照常', reach('sv-pc', '192.168.0.1', 8888) and reach('sv-pc', '192.168.0.1', 8081))
    ok('借分流程序绕回来也连不到（设备的局域网地址）', not reach('sv-rt', '192.168.0.1', 6800, 5252) and reach('sv-rt', '192.168.0.1', 8888, 5252))
    ok('设备自己照常用', reach('sv-rt', '127.0.0.1', 6800) and reach('sv-rt', '192.168.0.1', 6800))
    ok('IPv6 也有同样的规则', '--dport 6800' in x('ip6tables -S', 'sv-rt') and '-A INPUT ! -i lo -j TFSVC' in x('ip6tables -S', 'sv-rt'), x('ip6tables -S', 'sv-rt'))
    for b, n in (({'port': 9470, 'block': True}, 'TopFlow 自己的端口'), ({'port': 8081, 'block': True}, '不在列表里的'), ({'port': 'a', 'block': True}, '不是数字'), ({'port': 6800}, '缺参数')): st, r = call('POST', '/guard/service', b); ok('不收：' + n, st in (400, 409) and r.get('error'), (st, r))
    x('iptables -F INPUT', 'sv-rt'); L.terminate(); time.sleep(1); L = bg([LINKD, '9470'], 'sv-rt', E); time.sleep(5)
    ok('重新启动后仍挡住，记录不重复', not reach('sv-pc', '192.168.0.1', 6800) and len(log()) == 2 and x('iptables -S INPUT', 'sv-rt').count('TFSVC') == 1, (x('iptables -S INPUT', 'sv-rt'), log()))
    subprocess.run(['pkill', '-f', F + '/aria2c']); time.sleep(.5); L.terminate(); time.sleep(1); L = bg([LINKD, '9470'], 'sv-rt', E); time.sleep(4)
    g = call('GET', '/guard')[1]; s = {v['port']: v for v in g['services']}; ok('没在运行的，挡着的仍列出', s.get(6800, {}).get('running') is False and s[6800]['blocked'], g)
    st, g = call('POST', '/guard/service', {'port': 6800, 'block': False}); ok('放开后规则全拿走', st == 200 and [v['port'] for v in g['services']] == [8888] and 'TFSVC' not in x('iptables -S', 'sv-rt') + x('ip6tables -S', 'sv-rt'), g)
    L.terminate(); time.sleep(1); t = open(T + '/log').read(); ok('没有内存错误', 'ERROR' not in t and 'runtime error' not in t, t[-900:])
finally:
    clean(); shutil.rmtree(T, ignore_errors=True); shutil.rmtree(F, ignore_errors=True); MADE and os.path.isdir('/data') and not os.listdir('/data') and os.rmdir('/data')
print('失败', bad); sys.exit(bad > 0)
