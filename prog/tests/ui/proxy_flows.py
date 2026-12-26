"""The proxy pages against canned answers (the service itself: link/tests/proxy_lab.py).   proxy_flows.py RUNDIR SIM   (SIM without topflow-linkd next to it)"""
import sys, time, json, threading, http.server, re
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim, ROOT
run, binary = sys.argv[1], sys.argv[2]; bad = 0; VER = re.search(r'"([\d.]+)"', open(ROOT + '/../link/src/version.h').read())[1]
L = {"ok": True, "tc": True, "devices": []}
P = {"pins": [], "ok": True, "installed": True, "on": False, "state": "off", "error": "", "mode": "rule", "kill": True, "dead": False, "version": "", "chosen": "", "now": "", "conns": 0, "up": 0, "down": 0, "since": 0, "job": {"kind": "", "step": "", "error": ""}, "nodes": [], "subs": [], "direct": [], "pair": "", "check": {"at": 0, "verdict": 0, "items": []}, "out": {"via": [], "now": "", "usual": "5G", "up": [True, True, False]}}
CALLS = []
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, o, c=200): b = json.dumps(o, ensure_ascii=False).encode(); self.send_response(c); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self): self.out({"ok": True, "name": "topflow-linkd", "version": VER} if self.path == '/version' else P if self.path == '/proxy' else L if self.path == '/lan' else {}, 200 if self.path in ('/version', '/proxy', '/lan') else 404)
    def do_POST(self):
        b = json.loads(self.rfile.read(int(self.headers.get('content-length', 0))) or b'{}'); CALLS.append([self.path, b])
        if self.path == '/split/device':
            m, to = b['mac'], b['to']; L['devices'] = [x for x in L['devices'] if x['mac'] != m]; P['pins'] = [x for x in P['pins'] if x['mac'] != m]; P['direct'] = [x for x in P['direct'] if x != m]
            if to in ('5G', '4G1', '4G2'): L['devices'].append({"mac": m, "line": ('5G', '4G1', '4G2').index(to), "down": 0, "up": 0, "routed": True, "limited": False})
            elif to == 'direct': P['direct'].append(m)
            elif to: P['pins'].append({"mac": m, "node": to[5:]})
            return self.out({"ok": True})
        if self.path == '/proxy/pair': P['pair'] = 'http://192.168.0.1:9470/p?c=ab2cd3ef'
        if self.path == '/lan/line' or self.path == '/lan/limit':
            d = next((x for x in L['devices'] if x['mac'] == b['mac']), None)
            if not d: d = {"mac": b['mac'], "line": -1, "down": 0, "up": 0, "routed": False, "limited": False}; L['devices'].append(d)
            if 'line' in b: d['line'] = b['line']; d['routed'] = b['line'] >= 0
            else: d['down'] = b['down']; d['up'] = b['up']; d['limited'] = bool(b['down'] or b['up'])
            return self.out(L)
        if self.path == '/proxy/pin':
            P['pins'] = [x for x in P['pins'] if x['mac'] != b['mac']] + ([{"mac": b['mac'], "node": b['name']}] if b['name'] else []); P['direct'] = [m for m in P['direct'] if m != b['mac'] or not b['name']]
        if self.path == '/proxy/out': v = b['via']; P['out'] = {**P['out'], 'via': v, 'now': next((c for c in v if P['out']['up'][('5G', '4G1', '4G2').index(c)]), P['out']['usual'])}
        if self.path == '/proxy/device': P['direct'] = [m for m in P['direct'] if m != b['mac']] + ([] if b['on'] else [b['mac']])
        self.out(P if self.path.startswith('/proxy/') else {}, 200 if self.path.startswith('/proxy/') else 404)
threading.Thread(target=http.server.ThreadingHTTPServer(('127.0.0.1', 29464), H).serve_forever, daemon=True).start()
s = Sim(run, binary=binary)
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
def sent(p, b=None, t=4): return s.wait(lambda: any(c[0] == p and (b is None or c[1] == b) for c in CALLS), t)
def upd(**k): P.update(k); time.sleep(3)
NODES = [{"name": n, "type": t, "ms": m} for n, t, m in (("🇯🇵 日本 01 IPLC 专线", "Shadowsocks", 46), ("新加坡 02", "Vless", 88), ("United States – Los Angeles 03 Premium", "Hysteria2", 312), ("德国 04", "Trojan", 0), ("香港 05", "Vmess", -1))]
try:
    s.unlock(); go('sub:settings.html'); time.sleep(.5); s.shot('settings'); go('sub:proxy.html'); time.sleep(.8); s.shot('off'); go('x:px:on'); ok('没订阅就先去填', s.wait(lambda: s.state()['page'] == 'subs.html', 4), s.state()); ok('打开就要一个新码', sent('/proxy/pair')); time.sleep(1.5); s.shot('subs')
    go('back'); upd(subs=[{"name": "sub.example.com", "host": "sub.example.com", "count": 0}]); go('x:px:on'); ok('打开', sent('/proxy/on', {'on': True})); upd(state='starting', on=True, job={"kind": "on", "step": "正在载入节点", "error": ""}); s.shot('starting')
    upd(state='on', job={"kind": "", "step": "", "error": ""}, nodes=NODES, chosen='自动', now=NODES[0]['name'], conns=37, up=2.4e5, down=3.1e6, subs=[{"name": "sub.example.com", "host": "sub.example.com", "count": 5}, {"name": "自定义节点", "host": "", "count": 2}]); s.shot('on'); s.cmd('swipe 300 400 300 130 260'); time.sleep(.6); s.shot('on2')
    ok('没有模式了，有分流入口', not s.rect('a[href="act:x:px:mode:1"]') and s.rect('a[href="act:sub:stsplit.html"]')); go('x:px:kill'); ok('关断线保护要点两次', not sent('/proxy/kill', t=.6)); go('x:px:kill'); ok('关断线保护', sent('/proxy/kill', {'on': False}))
    P['out']['now'] = '5G'; time.sleep(3); s.cmd('swipe 300 130 300 400 260'); time.sleep(.6); ok('代理页有节点出站', s.rect('a[href="act:sub:pxout.html"]')); s.shot('proxy-out')
    go('sub:pxout.html'); time.sleep(.8); s.shot('out-default'); ok('没选过时不问备选', s.rect('a[href="act:x:px:out:1"]') and not s.rect('a[href="act:x:px:alt:0"]'))
    go('x:px:out:1'); ok('选卡 2', sent('/proxy/out', {'via': ['4G1']})); time.sleep(3); s.shot('out-2'); ok('选了以后可选备选', s.rect('a[href="act:x:px:alt:0"]') and not s.rect('a[href="act:x:px:alt:1"]'))
    go('x:px:alt:2'); ok('备选卡 3', sent('/proxy/out', {'via': ['4G1', '4G2']})); time.sleep(3); go('x:px:out:2'); ok('换成卡 3，备选去掉重复的', sent('/proxy/out', {'via': ['4G2']})); time.sleep(3); s.shot('out-3-down')
    s.cmd('swipe 300 400 300 130 260'); time.sleep(.6); s.shot('out-3-down2'); go('back'); time.sleep(.6); s.shot('proxy-out3'); go('sub:pxout.html', 'x:px:out:-1'); ok('恢复默认', sent('/proxy/out', {'via': []})); time.sleep(3); go('back')
    go('sub:nodes.html'); time.sleep(.5); s.shot('nodes'); go('x:px:test'); ok('测试延迟', sent('/proxy/test')); go('x:px:node:1'); ok('选节点', sent('/proxy/pick', {'name': '新加坡 02'})); go('x:px:auto'); ok('改回自动', sent('/proxy/pick', {'name': '自动'}))
    go('back', 'sub:subs.html'); time.sleep(1); s.cmd('swipe 300 400 300 80 260'); time.sleep(.6); s.shot('subs2'); go('x:px:del:1', 'x:px:del:1'); ok('删订阅', sent('/proxy/remove', {'index': 1})); go('x:px:update'); ok('更新订阅', sent('/proxy/update'))
    go('back', 'sub:purity.html'); ok('打开就检测', sent('/proxy/check')); upd(job={"kind": "check", "step": "正在查 DNS", "error": ""}); s.shot('purity-run')
    upd(job={"kind": "", "step": "", "error": ""}, check={"at": time.time(), "verdict": 2, "score": 24, "leak": 0, "items": [{"k": "可信分", "v": "24 分，高危，4 个库回答了", "l": 2}, {"k": "出口", "v": "198.51.100.5  JP Tokyo", "l": 3}, {"k": "类型", "v": "机房，Example Hosting Corporation Limited", "l": 1}, {"k": "代理标记", "v": "两个库都标成代理或 VPN", "l": 2}, {"k": "滥用记录", "v": "没有，网段评分 0.0039 (Low)", "l": 0}, {"k": "DNS", "v": "Japan - Example（9.9.9.9）", "l": 3}, {"k": "DNS 泄露", "v": "无，全部由代理解析", "l": 0}, {"k": "代理生效", "v": "已生效，出口与直连不同", "l": 0}, {"k": "IPv6", "v": "已拦截，不会绕过代理", "l": 0}]}); s.shot('purity'); s.cmd('swipe 300 400 300 100 260'); time.sleep(.6); s.shot('purity2')
    go('back', 'back', 'backfunc') if s.rect('a[href="act:backfunc"]') else None
    while s.state()['page']: s.act('back')
    M = 'a4:83:e7:11:22:33'
    go('sub:devices.html', 'x:dev:' + M); time.sleep(1); s.shot('device'); ok('设备页有走哪里和限速', s.rect('a[href="act:sub:egress.html"]') and s.rect('a[href="act:sub:limit.html"]'))
    way = lambda to: sent('/split/device', {'mac': M, 'to': to})
    go('sub:egress.html'); time.sleep(.8); s.shot('egress'); go('x:eg:direct'); ok('这台照常', way('direct')); time.sleep(3)
    go('x:eg:node:1'); ok('固定节点', way('node:新加坡 02')); time.sleep(3); s.shot('egress-node')
    go('x:eg:sim:1'); ok('只走卡 2', way('4G1')); time.sleep(3); s.shot('egress-sim')
    go('x:eg:def'); ok('改回跟着分流', way('')); time.sleep(3)
    go('back', 'sub:limit.html'); time.sleep(.8); go('x:lim:d:10'); ok('下载限 10', sent('/lan/limit', {'mac': M, 'down': 10, 'up': 0})); time.sleep(3); go('x:lim:u:5'); ok('上传限 5，下载不变', sent('/lan/limit', {'mac': M, 'down': 10, 'up': 5})); time.sleep(3); s.shot('limit')
    go('back'); time.sleep(3); s.shot('device-set'); ok('设备页写着限速', '10' in json.dumps(L))
    while s.state()['page']: s.act('back')
    P.update(state='down'); ok('断了首页提醒', s.wait(lambda: s.rect('.alert') is not None, 18)); s.shot('home-down'); go('sub:proxy.html') if s.rect('a[href="act:sub:proxy.html"]') else go('sub:alerts.html', 'sub:proxy.html'); time.sleep(.6); s.shot('down'); upd(state='on'); go('x:px:on', 'x:px:on'); ok('关闭代理', sent('/proxy/on', {'on': False}))
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
