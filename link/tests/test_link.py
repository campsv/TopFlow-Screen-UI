#!/usr/bin/env python3
"""Runs the service against the stand-in card and operator.   test_link.py LINKD"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.parse, urllib.request, urllib.error
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = sys.argv[1]; DP, LP = 29460, 29470
bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:900], flush=True)
def http(port, path, body=None, host='127.0.0.1', token=None, method=None):
    r = urllib.request.Request(f'http://{host}:{port}{path}', None if body is None else json.dumps(body).encode(), method=method, headers={'authorization': 'Bearer ' + token} if token else {})
    try:
        with urllib.request.urlopen(r, timeout=10) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
card = lambda **k: http(DP, '/test/' + urllib.parse.quote(json.dumps(k)))[1]
class Run:
    def __enter__(self):
        self.d = tempfile.mkdtemp(); self.sim = subprocess.Popen([sys.executable, HERE + '/sim_card.py', self.d, str(DP)])
        env = dict(os.environ, LINK_QMI_DIR=self.d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_DIR=self.d, LINK_QUICK='1', LINK_LAN_ALL='1', LINK_HOME=self.d, LINK_SHARE_PORT='29480', LINK_IW=HERE + '/fake_iw.py', LINK_NETDIR=self.d + '/net', LINK_EXIT_URL=f'http://127.0.0.1:{DP}/exit', LINK_SPEED_URL='http://127.0.0.1:29466', LINK_MWAN3=self.d + '/mwan3')
        os.makedirs(self.d + '/net/wlan0/phy80211'); os.makedirs(self.d + '/net/br-lan')
        open(self.d + '/mwan3', 'w').write(f'#!/bin/sh\nsleep 0.1\ncurl -s --noproxy "*" http://127.0.0.1:{DP}/mwan3\n'); os.chmod(self.d + '/mwan3', 0o755); self.env = env
        for _ in range(50):
            try: card(); break
            except Exception: time.sleep(.1)
        self.err = open(self.d + '/err', 'w'); self.p = subprocess.Popen([BIN, str(LP)], env=env, stderr=self.err)
        for _ in range(50):
            try: http(LP, '/version'); break
            except Exception: time.sleep(.1)
        return self
    def __exit__(self, *a):
        w = dev()['wrong']; ok('没有用设备上不存在的接口或参数', not w, w[:5])
        self.p.terminate(); self.p.wait(); self.sim.kill(); self.sim.wait(); e = open(self.d + '/err').read(); ok('服务程序没有报内存错误', not e, e); shutil.rmtree(self.d)
def st(): return http(LP, '/esim')[1]
def do(path, body=None, wait=15):
    c, r = http(LP, path, body or {})
    if c != 200: return c, r
    return done(wait)
def done(wait=15, until=('done', 'failed', 'cancelled')):
    e = time.time() + wait
    while time.time() < e:
        s = st()
        if s['job']['state'] in until: return 200, s
        time.sleep(.03)
    return 0, st()
on = lambda s: [p['iccid'] for p in s['profiles'] if p['enabled']]
A, B, T = '8986011234567890123', '8985200000000000456', '8901260000000000789'
with Run() as R:
    ok('没读过就无法改', http(LP, '/esim/enable', {'iccid': B})[0] == 409)
    c, s = do('/esim/scan'); ok('读出卡和列表', s['card'] == 'euicc' and len(s['profiles']) == 3 and s['free'] == 412000 and s['firmware'] == '4.2.0' and s['eid'].startswith('8904') and s['writable'], s)
    ok('名字是中文', s['profiles'][0]['name'] == '联通流量卡' and s['profiles'][1]['nickname'] == '旅行用', s)
    ok('正在用的无法切、无法删', http(LP, '/esim/enable', {'iccid': A})[0] == 409 and http(LP, '/esim/delete', {'iccid': A})[0] == 409)
    ok('不认识的卡号', http(LP, '/esim/enable', {'iccid': '123'})[0] == 404 and http(LP, '/esim/enable', {})[0] == 404)
    c, s = do('/esim/enable', {'iccid': B}); k = card(); ok('切换', s['job']['state'] == 'done' and on(s) == [B] and k['modem'] == B and not s['reboot_needed'] and not k['power'], s)
    ok('切换后告诉运营商，回执清除', not card()['receipts'] and [x[0] for x in card()['sent']].count('handleNotification') == 2, card()['sent'])
    # 通知：没网时留在卡上，有网后自动补发，也能手动发、再发一次、移除
    n = lambda s: [(x['op'], x['name']) for x in s['notes']]; told = lambda: [x[0] for x in card()['sent']].count('handleNotification')
    def until(f, t=6):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(.05)
        return False
    ok('发出的有记录，最近的在前', [(x['op'], x['name'], x['host']) for x in s['sent']] == [('enable', '旅行用', 'sm.example.com'), ('disable', '联通流量卡', 'sm.example.com')] and not s['notes'] and s['retry_in'] == 0 and abs(s['sent'][0]['at'] - time.time()) < 60, [s['sent'], s['notes'], s['retry_in']])
    card(offline=1); c, s = do('/esim/enable', {'iccid': T}); ok('没网：切换成功，两条通知留着并说明原因', s['job']['state'] == 'done' and n(s) == [('disable', '旅行用'), ('enable', 'T-Mobile')] and all('未联网' in x['why'] for x in s['notes']) and s['receipts'] == 2 and s['retry_in'] > 0, [s['job'], s['notes'], s['retry_in']])
    c, r = do('/esim/notify'); ok('没网时手动发，说明几条没发出', r['job']['state'] == 'failed' and r['job']['error'].startswith('2 条未发送：') and '未联网' in r['job']['error'], r['job'])
    k = r['job']['id']; card(offline=0); ok('有网后自动补发', until(lambda: not st()['notes']) and not card()['receipts'] and st()['job']['id'] == k and [x['op'] for x in st()['sent'][:2]] == ['enable', 'disable'] and st()['retry_in'] == 0, st())
    b4 = told(); time.sleep(1.5); ok('发完不再重复发', told() == b4, card()['sent'])
    i = st()['sent'][1]['id']; c, r = do('/esim/notify', {'sent': i}); ok('已发送的能再发一次', r['job']['state'] == 'done' and told() == b4 + 1 and len(r['sent']) == len(s['sent']) + 2, r['job'])
    card(offline=1); c, r = do('/esim/notify', {'sent': i}); ok('再发一次也会说失败原因', r['job']['state'] == 'failed' and '未联网' in r['job']['error'], r['job'])
    card(offline=0, receipts=[[60, 0x10, 'deaf.example.com', '8944000000000000001', None], [61, 0x80, 'sm.example.com', B, None], [62, 0x40, 'deaf.example.com', B, None]]); do('/esim/scan'); b4 = told()
    c, r = do('/esim/notify', {'seq': 61}); ok('只发其中一条', r['job']['state'] == 'done' and r['job']['name'] == '旅行用' and 61 not in [x[0] for x in card()['receipts']], [r['job'], card()['receipts']])
    c, r = do('/esim/notify', {'seq': 60}); ok('服务器拒收要说明，通知还在', r['job']['state'] == 'failed' and '拒收（500）' in r['job']['error'] and [x[0] for x in card()['receipts']] == [60, 62] and r['notes'][0]['name'] == '', [r['job'], r['notes']])
    b4 = told(); until(lambda: told() > b4); time.sleep(.2); ok('同一台服务器拒收后，这一轮不再逐条试', told() - b4 <= 2 and all('拒收' in x['why'] for x in st()['notes']), [told() - b4, st()['notes']])
    c, r = do('/esim/forget', {'seq': 60}); ok('移除一条，不发送', r['job']['state'] == 'done' and [x['seq'] for x in r['notes']] == [62] and [x[0] for x in card()['receipts']] == [62], r['job'])
    ok('没有的、写错的都拒绝', [http(LP, '/esim/forget', b)[0] for b in ({'seq': 60}, {}, {'seq': -1}, {'seq': 'x'})] == [404, 400, 400, 400] and [http(LP, '/esim/notify', b)[0] for b in ({'seq': 99}, {'sent': 999}, {'seq': 62, 'sent': 1}, {'seq': -5})] == [404, 404, 400, 400])
    do('/esim/forget', {'seq': 62}); ok('一条都没有时说明', http(LP, '/esim/notify', {})[0] == 409, st()['notes'])
    ok('签名内容不外传，文件只有 root 能读', 'body' not in json.dumps(st()) and os.stat(R.d + '/esim_notes.json').st_mode & 0o777 == 0o600)
    card(offline=1); do('/esim/enable', {'iccid': B}); do('/esim/scan'); w = [x['why'] for x in st()['notes']]; ok('重新读卡后仍知道上次的失败原因', len(w) == 2 and all(w), w)
    R.p.terminate(); R.p.wait(); card(offline=0, sent=[]); R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err)
    ok('重启后不用打开页面也会补发', until(lambda: not card()['receipts'], 12) and told() == 2 and until(lambda: len(st()['sent']) > 2) and [x['name'] for x in st()['sent'][:2]] == ['旅行用', 'T-Mobile'] and st()['card'] == 'euicc', [card()['receipts'], card()['sent'], st()])
    do('/esim/scan')
    card(busy=3); c, s = do('/esim/enable', {'iccid': A}); ok('卡在忙会重试', s['job']['state'] == 'done' and on(s) == [A], s)
    card(busy=99); http(LP, '/esim/enable', {'iccid': B}); time.sleep(.15); ok('重试时可以停', http(LP, '/esim/cancel', {})[0] == 200); c, s = done(); ok('停下后没有切', s['job']['state'] == 'cancelled' and on(s) == [A], s)
    c, s = do('/esim/enable', {'iccid': B}); ok('一直忙要说明', s['job']['state'] == 'failed' and '持续繁忙' in s['job']['error'], s['job'])
    card(busy=0, lost=1); c, s = do('/esim/enable', {'iccid': B}); ok('没收到回答但其实换了', s['job']['state'] == 'done' and on(s) == [B], s)
    card(follow=False, cycle=True, power=[]); c, s = do('/esim/enable', {'iccid': T}); k = card(); ok('基带没跟上就给卡重新上电', s['job']['state'] == 'done' and on(s) == [T] and k['power'] == ['radio1', 'off', 'on', 'radio0'] and k['mode'] == 0, [s['job'], k['power']])
    card(follow=False, cycle=False, power=[]); c, s = do('/esim/enable', {'iccid': A}); ok('还不行就请重新启动', s['job']['state'] == 'failed' and '重新启动' in s['job']['error'] and s['reboot_needed'] and on(s) == [A] and card()['mode'] == 0, s)
    c, s = do('/esim/scan'); ok('重新启动前一直提醒', s['reboot_needed'] and s['writable'], s); card(modem=A); c, s = do('/esim/scan'); ok('跟上后提醒消失', not s['reboot_needed'], s); card(follow=True)
    c, s = do('/esim/rename', {'iccid': T, 'name': '美国 卡'}); ok('重命名', [p['nickname'] for p in s['profiles'] if p['iccid'] == T] == ['美国 卡'], s)
    ok('名字太长', http(LP, '/esim/rename', {'iccid': T, 'name': '长' * 22})[0] == 400 and http(LP, '/esim/rename', {'iccid': T, 'name': 'a\nb'})[0] == 400)
    c, s = do('/esim/rename', {'iccid': T, 'name': ''}); ok('清掉名字', [p['nickname'] for p in s['profiles'] if p['iccid'] == T] == [''], s)
    c, s = do('/esim/delete', {'iccid': T}); ok('删除', s['job']['state'] == 'done' and len(s['profiles']) == 2 and not card()['receipts'], s)
    # 安装
    for code in ('', 'hello', 'LPA:2$a.example.com$X', 'LPA:1$bad host$X', 'LPA:1$a.example.com$X Y', 'LPA:1$http://x$Y', 'LPA:1$' + 'a' * 290): 
        if http(LP, '/esim/download', {'code': code})[0] != 400: ok('拒绝不对的激活码 ' + code[:30], False)
    ok('要确认码的先问', http(LP, '/esim/download', {'code': 'LPA:1$sm.example.com$CC1$$1'})[0] == 422)
    http(LP, '/esim/download', {'code': ' lpa:1$sm.example.com$GOOD-1 \n'}); c, s = done(until=('confirm', 'failed')); ok('先给看是什么', s['job']['state'] == 'confirm' and s['job']['name'] == '出国流量 5GB' and s['job']['provider'] == 'Example Mobile' and len(s['profiles']) == 2, s['job'])
    ok('确认前别的操作要等', http(LP, '/esim/scan', {})[0] == 409); http(LP, '/esim/answer', {'accept': True}); c, s = done(); ok('装好', s['job']['state'] == 'done' and len(s['profiles']) == 3 and not s['profiles'][2]['enabled'] and s['profiles'][2]['name'] == '出国流量 5GB', s)
    k = card(); ok('装好后回执已发、没有占着通道', not k['receipts'] and k['channels'] <= 1 and k['session'] is None, k)
    ok('状态里没有激活码', 'GOOD-1' not in json.dumps(st()) and 'LPA' not in json.dumps(st()).upper())
    def down(code, confirm=None, accept=True, ac=None):
        c, r = http(LP, '/esim/download', {'code': code, **({'confirm': confirm} if confirm else {})})
        if c != 200: return r
        c, s = done(until=('confirm', 'failed', 'cancelled'))
        if s['job']['state'] == 'confirm': http(LP, '/esim/answer', {'accept': accept, **({'confirm': ac} if ac else {})}); c, s = done()
        return s
    s = down('LPA:1$sm.example.com$GOOD-1'); ok('重复安装', s['job']['state'] == 'failed' and '卡内已有' in s['job']['error'] and len(s['profiles']) == 3 and not card()['receipts'], s['job'])
    card(sent=[]); s = down('LPA:1$sm.example.com$GOOD-2', accept=False); ok('看了不装', s['job']['state'] == 'cancelled' and ['cancelSession', 0] in card()['sent'] and ['cancelSession', 'sm.example.com'] in card()['sent'], [s['job'], card()['sent']])
    for m, w in (('USED', '已使用'), ('OLD', '过期'), ('ODD', 'Something')): s = down('LPA:1$sm.example.com$' + m); ok('运营商拒绝：' + m, s['job']['state'] == 'failed' and w in s['job']['error'], s['job'])
    s = down('LPA:1$dead.example.com$X'); ok('连不上服务器', '无法连接' in s['job']['error'], s['job']); s = down('LPA:1$tls.example.com$X'); ok('证书不对就不装', '证书' in s['job']['error'], s['job'])
    card(profiles=[p for p in card()['profiles'] if p[0] != '8944110000000000999']); s = down('LPA:1$sm.example.com$CC1$$1', '9999'); ok('确认码错误', '确认码错误' in s['job']['error'], s['job'])
    http(LP, '/esim/download', {'code': 'LPA:1$sm.example.com$CC2'}); c, s = done(until=('confirm', 'failed')); ok('码里没写也能发现要确认码', s['job']['need_code'] and http(LP, '/esim/answer', {'accept': True})[0] == 422, s['job']); http(LP, '/esim/answer', {'accept': True, 'confirm': '1234'}); c, s = done(); ok('补上确认码装好', s['job']['state'] == 'done' and len(s['profiles']) == 3, s)
    card(free=1000); do('/esim/delete', {'iccid': '8944110000000000999'}); card(free=1000); s = down('LPA:1$sm.example.com$GOOD'); ok('空间不够', '空间不足' in s['job']['error'], s['job']); card(free=400000)
    http(LP, '/esim/download', {'code': 'LPA:1$sm.example.com$GOOD'}); done(until=('confirm',)); c, s = done(wait=8); ok('太久不确认就停', s['job']['state'] == 'failed' and '确认超时' in s['job']['error'] and card()['session'] is None, s['job'])
    card(receipts=[[99, 0x10, 'deaf.example.com', B, None]]); do('/esim/rename', {'iccid': B, 'name': 'x'}); s = down('LPA:1$sm.example.com$GOOD'); ok('运营商收不到回执就留着', [r[0] for r in card()['receipts']] == [99] and s['receipts'] == 1, card()['receipts']); card(receipts=[])
    # 换卡、别的卡
    card(eid='89049032000001000000099999999999'); c, s = do('/esim/delete', {'iccid': B}); ok('换了张卡就不动它', s['job']['state'] == 'failed' and '已更换' in s['job']['error'] and len(card()['profiles']) == 3, s['job'])
    do('/esim/scan'); card(src='1'); c, s = do('/esim/delete', {'iccid': B}); ok('用着内置卡时不动', '切换为实体卡' in s['job']['error'] and len(card()['profiles']) == 3, s['job']); c, s = do('/esim/scan'); ok('内置卡不读', s['card'] == 'builtin' and not s['profiles'], s)
    card(src=''); card(src='0', modem='8986000000000000000'); card(eid='89049032000001000000077777777777'); c, s = do('/esim/scan'); ok('卡和基带对不上时只能看', s['card'] == 'euicc' and not s['writable'], s); c, s = do('/esim/delete', {'iccid': B}); ok('对不上不执行', '不一致' in s['job']['error'] and len(card()['profiles']) == 3, s['job'])
    card(kind='plain'); c, s = do('/esim/scan'); ok('普通 SIM 卡', s['card'] == 'ordinary', s); card(kind='none'); c, s = do('/esim/scan'); ok('没插卡', s['card'] == 'none' and s['job']['state'] == 'failed', s)
    card(kind='euicc', aid='A06573746B6D65FFFFFFFF4953442D52', modem=on({'profiles': [{'iccid': p[0], 'enabled': p[4]} for p in card()['profiles']]})[0]); c, s = do('/esim/scan'); ok('eSTK 的卡也认得', s['card'] == 'euicc' and s['writable'], s); time.sleep(1.6); ok('没人用了就把通道还给卡', card()['channels'] == 0, card()['channels'])
    ok('列表分段取，不带图标', card()['steps'] in (0, 1) and card()['log'].count('BF2D') > 3)
    # 通道占满：先给卡重新上电
    card(chmax=0, freed=1, power=[]); c, s = do('/esim/scan'); ok('通道占满要说清楚', s['card'] == 'full' and s['job']['state'] == 'done' and '占满' in s['message'] and '插好' not in s['message'] and not card()['power'], s)
    ok('占满时无法改', http(LP, '/esim/delete', {'iccid': B})[0] == 409)
    c, s = do('/esim/scan', {'power': True}); k = card(); ok('重新上电后读到', s['card'] == 'euicc' and s['writable'] and k['power'] == ['radio1', 'off', 'on', 'radio0'] and k['mode'] == 0, [s['card'], s['job'], k['power']])
    card(chmax=0, freed=0, channels=0); time.sleep(1.6); c, s = do('/esim/rename', {'iccid': B, 'name': 'y'}); ok('用到一半又占满', s['job']['state'] == 'failed' and '占满' in s['job']['error'] and s['card'] == 'full', s['job'])
    c, s = do('/esim/scan', {'power': True}, 30); ok('上电也没用就照实说，射频要恢复', s['card'] == 'full' and card()['mode'] == 0, s['job']); card(chmax=19); do('/esim/scan')
    card(longest=260); c, s = do('/esim/scan'); ok('基带只肯传短的也读得到', s['card'] == 'euicc' and len(s['profiles']) == 3, [s['card'], s['message']]); card(longest=4000)
    # 局域网访问
    import socket; ip = next((a for a in subprocess.check_output(['hostname', '-I'], text=True).split() if '.' in a), None)
    if ip:
        ok('局域网要登录', http(LP, '/esim', host=ip)[0] == 401 and http(LP, '/esim', host=ip, token='bad')[0] == 401 and http(LP, '/esim', host=ip, token='good-token')[0] == 200 and http(LP, '/quit', {}, host=ip, token='good-token')[0] == 404)
    else: print('跳过 局域网访问（这台电脑的地址是', ip, '）')
    for raw in (b'\r\n\r\n', b'GET\r\n\r\n', b'POST /esim/scan HTTP/1.1\r\ncontent-length: 99999999\r\n\r\n', b'POST /esim/scan HTTP/1.1\r\ncontent-length: -5\r\n\r\n', b'A' * 20000, b'POST /esim/download HTTP/1.1\r\ncontent-length: 5\r\n\r\n[1,2]'):
        k = socket.create_connection(('127.0.0.1', LP)); k.sendall(raw); k.shutdown(socket.SHUT_WR)
        try: k.recv(999)
        except ConnectionError: pass
        k.close()
    ok('乱来的请求弄不坏', http(LP, '/version')[0] == 200)
def dv(): return http(LP, '/dev')[1]
def go(path, body=None, wait=40):
    c, r = http(LP, path, body or {})
    if c != 200: return c, r
    e = time.time() + wait
    while time.time() < e:
        s = dv()
        if s['job']['state'] != 'running': return 200, s
        time.sleep(.05)
    return 0, dv()
L = lambda s: {l['id']: (l['on'], l['up']) for l in s['lines']}
K = lambda s: {l['id']: l['card'] for l in s['lines']}
with Run() as R:
    s = dv(); ok('三路都开着', L(s) == {'5G': (True, 1), '4G1': (True, 1), '4G2': (True, 1)} and s['bonded'] == 0, s)
    c, s = go('/dev/line', {'id': '4G1', 'on': False}); ok('关 4G1', s['job']['state'] == 'done' and L(s)['4G1'] == (False, 0) and not dev()['links']['zte_mwan4'] and dev()['links']['zte_mwan3'], s)
    c, s = go('/dev/line', {'id': '4G2', 'on': False}); ok('再关 4G2，5G 还在', s['job']['state'] == 'done' and dev()['links'] == {'zte_mwan2': True, 'zte_mwan3': False, 'zte_mwan4': False}, s)
    cf = lambda i: open(R.d + f'/cfun{i}').read().strip() if os.path.exists(R.d + f'/cfun{i}') else '1'
    ok('只关数据时卡还登记着，射频不动', cf(1) == '1' and cf(2) == '1' and K(dv()) == {'5G': True, '4G1': True, '4G2': True}, [cf(1), cf(2)])
    c, s = go('/dev/line', {'id': '5G', 'on': False}); ok('最后一张不让关', s['job']['state'] == 'failed' and '至少' in s['job']['error'] and dev()['links']['zte_mwan2'], s['job'])
    dev(links={'zte_mwan2': True, 'zte_mwan3': True, 'zte_mwan4': True}); time.sleep(2.5); ok('设备自己又打开就再关掉', not dev()['links']['zte_mwan4'] and not dev()['links']['zte_mwan3'], dev()['links'])
    c, s = go('/dev/card', {'id': '4G1', 'on': False}); ok('彻底关闭 4G1 整张卡', s['job']['state'] == 'done' and cf(1) == '4' and K(s)['4G1'] is False and cf(2) == '1', [s['job'], cf(1)])
    open(R.d + '/cfun1', 'w').write('1\n'); e = time.time() + 12
    while time.time() < e and cf(1) != '4': time.sleep(.2)
    ok('射频被打开也再关掉', cf(1) == '4', cf(1))
    R.p.terminate(); R.p.wait(); R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err); time.sleep(.6); ok('重新启动后还记得', L(dv())['4G1'][0] is False and K(dv())['4G1'] is False and K(dv())['4G2'] is True and L(dv())['5G'][0] is True, dv()['lines'])
    time.sleep(1); ok('重新启动后只关数据的卡射频照样开着', cf(2) == '1' and cf(1) == '4', [cf(1), cf(2)])
    c, s = go('/dev/line', {'id': '4G1', 'on': True}); ok('整张卡关着时打开数据：记下，等卡打开', s['job']['state'] == 'failed' and '已关闭' in s['job']['error'] and L(s)['4G1'][0] is True and not dev()['links']['zte_mwan4'], s['job'])
    c, s = go('/dev/card', {'id': '4G1', 'on': True}); ok('打开整张卡，数据跟着回来', s['job']['state'] == 'done' and cf(1) == '1' and K(s)['4G1'] is True and dev()['links']['zte_mwan4'], s['job'])
    go('/dev/line', {'id': '4G1', 'on': False})
    c, s = go('/dev/agg', {'on': True}); ok('只剩一张无法聚合', s['job']['state'] == 'failed' and '要两张' in s['job']['error'], s['job'])
    go('/dev/line', {'id': '4G1', 'on': True}); c, s = go('/dev/line', {'id': '4G2', 'on': True}); ok('重新打开', all(dev()['links'].values()) and cf(1) == '1' and cf(2) == '1', [s, cf(1), cf(2)])
    c, s = go('/dev/line', {'id': '5G', 'on': False}); ok('关掉 5G，只用 4G', s['job']['state'] == 'done' and dev()['links'] == {'zte_mwan2': False, 'zte_mwan3': True, 'zte_mwan4': True} and cf(1) == '1', s['job'])
    c, s = go('/dev/data', {'on': False}); s = dv(); ok('只开 4G 时关蜂窝数据', c == 200 and s['data_off'] and not any(dev()['links'].values()), [c, s.get('data_off'), dev()['links']])
    dev(links={'zte_mwan2': False, 'zte_mwan3': True, 'zte_mwan4': True}); time.sleep(2.5); ok('关着数据时线路不会自己回来', not any(dev()['links'].values()), dev()['links'])
    c, s = go('/dev/data', {'on': True}); s = dv(); ok('只开 4G 时能重新打开蜂窝数据，5G 还是关着', c == 200 and not s['data_off'] and dev()['links'] == {'zte_mwan2': False, 'zte_mwan3': True, 'zte_mwan4': True} and L(s)['5G'][0] is False, [c, dev()['links']])
    c, s = go('/dev/redial'); ok('5G 关着时重拨 4G 卡', s['job']['state'] == 'done' and cf(1) == '1' and dev()['links']['zte_mwan4'], s['job'])
    c, s = go('/dev/line', {'id': '5G', 'on': True}); ok('再打开 5G', s['job']['state'] == 'done' and all(dev()['links'].values()), s['job'])
    c, s = go('/dev/card', {'id': '5G', 'on': False}); ok('彻底关闭 5G 整张卡：射频进低功耗', s['job']['state'] == 'done' and card()['mode'] == 1 and dev()['links'] == {'zte_mwan2': False, 'zte_mwan3': True, 'zte_mwan4': True} and K(s)['5G'] is False and L(s)['5G'][0] is True, [s['job'], card()['mode']])
    c, s = go('/dev/scan'); ok('5G 整张关着无法搜网', s['job']['state'] == 'failed' and '卡 1 已关' in s['job']['error'], s['job'])
    c, s = go('/dev/card', {'id': '4G1', 'on': False}); go('/dev/card', {'id': '4G2', 'on': False}); s = dv(); ok('最后一张开着的卡不让彻底关', K(s)['4G2'] is True and cf(2) == '1', s['lines'])
    go('/dev/card', {'id': '4G1', 'on': True})
    c, s = go('/dev/card', {'id': '5G', 'on': True}); ok('打开 5G 整张卡', s['job']['state'] == 'done' and card()['mode'] == 0 and all(dev()['links'].values()) and K(s)['5G'] is True, [s['job'], dev()['links']])
    c, s = go('/dev/agg', {'on': True}); ok('打开聚合', s['job']['state'] == 'done' and s['bonded'] == 1, s['job'])
    # 5G 卡连不上聚合服务器：关两张 4G 以前会一起断网
    dev(need={'bonded_with': ['zte_mwan3', 'zte_mwan4']}, breaks=True, calls=[]); c, s = go('/dev/line', {'id': '4G1', 'on': False}); ok('聚合时关一张', s['job']['state'] == 'done' and s['bonded'] == 1, s['job'])
    c, s = go('/dev/line', {'id': '4G2', 'on': False}); k = dev(); ok('只剩 5G 就自动关聚合，5G 不断', s['job']['state'] == 'done' and k['mode'] == 'MULTIWAN' and not k['stuck_routes'] and ['mwan3'] in k['calls'] and k['links'] == {'zte_mwan2': True, 'zte_mwan3': False, 'zte_mwan4': False}, [s['job'], k['mode'], k['links']])
    go('/dev/line', {'id': '4G1', 'on': True}); go('/dev/line', {'id': '4G2', 'on': True}); dev(need={'dead': ['zte_mwan2']}); go('/dev/line', {'id': '4G1', 'on': False})
    c, s = go('/dev/line', {'id': '4G2', 'on': False}); ok('5G 自己就上不了网：恢复原样并说明', s['job']['state'] == 'failed' and '漫游' in s['job']['error'] and dev()['links']['zte_mwan3'] and L(s)['4G2'][0] is True, s)
    dev(need={}, stubborn=['zte_mwan3']); c, s = go('/dev/line', {'id': '4G2', 'on': False}); ok('设备不听就照实说', s['job']['state'] == 'failed' and L(s)['4G2'][0] is True, s['job']); dev(stubborn=[])
    dev(net=False); c, s = go('/dev/line', {'id': '4G2', 'on': False}); ok('本来就没网时也能关', s['job']['state'] == 'done', s['job']); dev(net=True)
    # 选网
    c, s = go('/dev/scan'); n = s['select']['list']; ok('搜网', s['job']['state'] == 'done' and [(x['plmn'], x['rat'], x['state']) for x in n] == [('46001', '12', 2), ('46011', '7', 1), ('46000', '7', 3)] and n[2]['name'] == '中国移动', s['select'])
    ok('没搜到的无法选', go('/dev/pick', {'plmn': '310260', 'rat': '7'})[0] == 404)
    c, s = go('/dev/pick', {'plmn': '46011', 'rat': '7'}); ok('选一个', s['job']['state'] == 'done' and s['select']['manual'] == 1 and [x['state'] for x in s['select']['list']] == [1, 2, 3], s['select'])
    c, s = go('/dev/pick', {}); ok('改回自动', s['job']['state'] == 'done' and s['select']['manual'] == 0 and dev()['nsm'] == 'auto_select', s['select'])
    dev(reg='manual_fail'); c, s = go('/dev/pick', {'plmn': '46011', 'rat': '7'}); ok('登记不上就改回自动', s['job']['state'] == 'failed' and dev()['nsm'] == 'auto_select' and '拒绝' in s['job']['error'] and dev()['nreg'] >= 2, s['job'])
    dev(reg='manual_success', regs=['manual_fail'], reg_seq=['manual_fail', 'manual_fail', 'manual_fail', 'manual_selecting', 'manual_success'], nreg=0); c, s = go('/dev/pick', {'plmn': '46011', 'rat': '7'}); ok('上一次失败的结果还挂着时不当成被拒', s['job']['state'] == 'done' and s['select']['manual'] == 1 and dev()['nreg'] == 1, s['job'])
    go('/dev/pick', {}); dev(reg_seq=None, reg_first=True, nreg=0); c, s = go('/dev/pick', {'plmn': '46011', 'rat': '7'}); ok('刚搜完第一次被拒，再试一次就登记上', s['job']['state'] == 'done' and dev()['nreg'] == 2 and dev()['nsm'] == 'manual_select', s['job'])
    dev(reg_first=False); go('/dev/pick', {})
    dev(scan_drop=True, calls=[]); c, s = go('/dev/scan', wait=60); k = dev(); ok('搜网后基带不回网络：让它重新登记，5G 接回来', s['job']['state'] == 'done' and not k['detached'] and k['links']['zte_mwan2'] and any(x[1] == 'nwinfo_set_netselect' for x in k['calls']), [s['job'], k['detached'], k['links']])
    dev(scan_drop='hard', calls=[]); card(power=[]); c, s = go('/dev/scan', wait=60); k = dev(); ok('还是不回就重新启动 5G 射频，不用重新启动设备', s['job']['state'] == 'done' and not k['detached'] and k['links']['zte_mwan2'] and card()['power'][-2:] == ['radio1', 'radio0'] and card()['mode'] == 0, [s['job'], k['detached'], card()['power']])
    dev(scan_drop=False)
    go('/dev/pick', {'plmn': '46011', 'rat': '7'}); dev(scan_drop=True, calls=[]); c, s = go('/dev/scan', wait=60); k = dev(); ok('手动选过网时搜完回到选的那个网络', s['job']['state'] == 'done' and k['links']['zte_mwan2'] and any(x[1] == 'nwinfo_manual_register' for x in k['calls']) and k['nsm'] == 'manual_select', [s['job'], k['links']])
    dev(scan_drop=False); go('/dev/pick', {})
    dev(scan_end='manual_search_fail'); c, s = go('/dev/scan'); ok('没搜到', s['job']['state'] == 'failed', s['job']); dev(scan_end='manual_selected', found=[{'name': 'Example', 'mcc_mnc': '51502', 'rat': 'LTE', 'status': 'available'}]); c, s = go('/dev/scan'); ok('另一种写法的列表', s['select']['list'][0]['plmn'] == '51502', s['select'])
    # 收短信
    c, s = go('/dev/sms', {'on': True}); ok('临时换到能收短信的网络', s['job']['state'] == 'done' and dev()['select'] == 'LTE_AND_5G', s['job']); time.sleep(3.3); ok('时间到自动换回', dev()['select'] == 'WL_AND_5G' and dv()['sms']['left'] == 0, dev()['select'])
    dev(select='Only_LTE'); c, s = go('/dev/sms', {'on': True}); ok('不是 SA 就不用换', s['job']['state'] == 'failed' and dev()['select'] == 'Only_LTE', s['job']); dev(select='WL_AND_5G')
    go('/dev/guard', {'on': True}); time.sleep(2.2); ok('没漫游时不动', dev()['select'] == 'WL_AND_5G'); dev(roam='Roaming'); time.sleep(2.4); ok('漫游时不用 SA', dev()['select'] == 'LTE_AND_5G' and dv()['sms']['guarding'], dev()['select'])
    dev(roam='Home'); time.sleep(5.2); ok('回来后换回', dev()['select'] == 'WL_AND_5G', dev()['select']); dev(roam='Roaming'); time.sleep(2.4); dev(select='Only_5G'); time.sleep(3); ok('你自己改了就不抢', dev()['select'] == 'Only_5G', dev()['select'])
    dev(select='WL_AND_5G'); go('/dev/guard', {'on': True}); time.sleep(2.4); go('/dev/guard', {'on': False}); time.sleep(2.4); ok('关掉开关就换回', dev()['select'] == 'WL_AND_5G' and not dv()['sms']['guarding'], dev()['select'])
    # 流量
    ac = lambda k=0: dv()['accounts'][k]
    G = 1 << 30; mods = lambda k, **v: dev(modems=[dict(m, **v) if i == k else m for i, m in enumerate(dev()['modems'])])
    ok('三张卡各有一本账，第一本接着以前的数', [a['known'] for a in dv()['accounts']] == [True] * 3 and ac()['used'] >= 7 * G and ac(1)['used'] == 0, dv()['accounts'])
    c, s = go('/dev/plan', {'bytes': 100 << 30, 'on': True, 'ratio': 90}); k = dev()['limit']; ok('套餐，也告诉原厂', ac()['plan'] == 100 << 30 and ac()['on'] and ac()['ratio'] == 90 and k['value'] == str(100 << 30) and k['subid'] == 1 and k['ratio'] == 90, [s['accounts'], k])
    u0 = ac()['used']; go('/dev/used', {'bytes': 8 * G}); go('/dev/day', {'id': '5G', 'day': 12}); ok('5G 的校准和清零日也告诉原厂', dev()['month'][0] == 8 * G and ac()['used'] == 8 * G and ac()['day'] == 12 and ['zwrt_data', 'set_wwandst_clearday', {'source_module': 'web', 'cid': 1, 'subid': 1, 'clearday': 12, 'enable': 1}] in dev()['calls'], [ac(), dev()['calls'][-3:]])
    dev(noset=True); c, s = go('/dev/plan', {'bytes': 20 << 30, 'on': False}); ok('原厂不收也照样记住', ac()['plan'] == 20 << 30 and not ac()['on'], ac()); dev(noset=False)
    go('/dev/plan', {'id': '4G1', 'bytes': 10 * G, 'on': True, 'ratio': 80}); go('/dev/used', {'id': '4G1', 'bytes': 7 * G}); go('/dev/day', {'id': '4G1', 'day': 15}); ok('4G1 自己的套餐', (ac(1)['plan'], ac(1)['used'], ac(1)['day'], ac(1)['on']) == (10 * G, 7 * G, 15, True) and ac()['plan'] == 20 << 30 and ac(2)['plan'] == 0, dv()['accounts'])
    mods(1, rx=2000 + 2 * G, secs=200); time.sleep(.8); ok('跑了 2 GB 就加 2 GB', ac(1)['used'] == 9 * G and ac(2)['used'] == 0, dv()['accounts'])
    mods(1, rx=5 * 1024, secs=3); time.sleep(.8); ok('重新拨号后计数从头来，不会多算少算', ac(1)['used'] == 9 * G + 5 * 1024, ac(1))
    old = dev()['modems'][1]['iccid']; mods(1, iccid='8986021234567899999', rx=10 * G, secs=5); time.sleep(.8); a1 = ac(1); ok('换一张卡就是另一本账', a1['plan'] == 0 and a1['used'] == 10 * G and not a1['on'], a1)
    mods(1, iccid=old, rx=1024, secs=1); time.sleep(.8); ok('换回来接着算', ac(1)['plan'] == 10 * G and ac(1)['used'] == 9 * G + 6 * 1024, ac(1))
    mods(1, iccid=''); time.sleep(.8); mods(1, iccid=old); time.sleep(.8); mods(1, rx=0, secs=0); time.sleep(.8); mods(1, rx=1024, secs=2); time.sleep(.8); ok('一时读不到卡号或流量，不会重复计入', ac(1)['used'] == 9 * G + 6 * 1024, ac(1))
    lg = [x['text'] for x in http(LP, '/dev/log')[1]['log']]; ok('到 80% 记一笔', any('80%' in x and '卡 2' in x for x in lg), lg)
    mods(2, up=False); time.sleep(.8); mods(2, up=True); time.sleep(.8); lg = [x['text'] for x in http(LP, '/dev/log')[1]['log']]; ok('断开和恢复都有记录', any(x == '卡 3 已断开' for x in lg) and any('卡 3 已恢复' in x for x in lg), lg)
    dev(thermal=2); time.sleep(.7); dev(thermal=0); time.sleep(.7); lg = [x['text'] for x in http(LP, '/dev/log')[1]['log']]; ok('过热有记录', '设备过热，已限速' in lg and lg[0] == '温度已恢复正常', lg[:3])
    ce = http(LP, '/dev/log')[1]['cells']; ok('基站记录', {(x['line'], x['pci'], x['band'], x['now']) for x in ce} == {('5G', 88, 'n78', True), ('4G1', 12, 'B3', True), ('4G2', 13, 'B1', True)} and all(x['mbps'] == 8 for x in ce), ce)
    mods(0, pci=90, rsrp=-70); time.sleep(.8); mods(0, rsrp=-60); time.sleep(.8); mods(0, rsrp=-99); time.sleep(.8); ce = [x for x in http(LP, '/dev/log')[1]['cells'] if x['line'] == '5G']; ok('换了基站多一条，记最好的信号', len(ce) == 2 and ce[0]['pci'] == 90 and ce[0]['rsrp'] == -60 and not ce[1]['now'], ce)
    # 出口与延迟
    c, s = go('/dev/exit'); x = s['exit']; ok('出口与延迟', s['job']['state'] == 'done' and x['ip'] == '203.0.113.9' and x['country'] == 'JP' and x['asn'] == 'AS64500' and x['org'] == 'Example Net' and len(x['to']) == 6, [s['job'], x])
    c, s = go('/dev/probes', {'list': [{'name': '本机', 'host': '127.0.0.1'}, {'name': '', 'host': 'nothing.invalid'}]}); cf = json.load(open(R.d + '/config.json')); ok('自己定要测的网站，写进 config.json', [p['host'] for p in cf['probes']] == ['127.0.0.1', 'nothing.invalid'] and cf['probes'][1]['name'] == 'nothing.invalid', cf)
    cf['probes'] = [{'name': 'A', 'host': '127.0.0.1', 'port': LP}, {'name': 'B', 'host': '127.0.0.1', 'port': 1}, {'host': 'bad host; rm'}]; json.dump(cf, open(R.d + '/config.json', 'w')); c, s = go('/dev/exit'); x = s['exit']['to']; ok('手改文件也生效；通的有毫秒，不通的是 -1', len(x) == 2 and 0 < x[0]['ms'] < 50 and x[1]['ms'] == -1, x)
    open(R.d + '/config.json', 'w').write('{"probes": [oops'); ok('文件写坏了：不覆盖，说出来', dv()['config_bad'] and http(LP, '/dev/screen', {'sleep_double_press': 'redial'})[0] == 409 and open(R.d + '/config.json').read() == '{"probes": [oops'); os.unlink(R.d + '/config.json')
    ok('不对的网址', http(LP, '/dev/probes', {'list': [{'host': 'a b.com'}]})[0] == 400 and http(LP, '/dev/probes', {'list': [{'host': 'x.com'}] * 7})[0] == 400)
    http(LP, '/dev/screen', {'sleep_double_press': 'redial'}); ok('屏幕的设置', dv()['screen'] == {'sleep_double_press': 'redial'} and http(LP, '/dev/screen', {'sleep_double_press': 'x'})[0] == 400, dv()['screen'])
    # 重拨
    T0 = {"sig": {"78": [-92, 11.0], "41": [-97, 4.0], "28": [-78, 13.0], "1": [-88, 9.0]}, "all": "1,3,28,41,78,79", "bands": "1,3,28,41,78,79", "sets": [], "refuse": False}
    dev(tune=T0); c, s = go('/dev/tune', wait=90); t = s.get('tune', {}); sets = dev()['tune']['sets']
    ok('信号优化：挑出最好的频段并锁定', s['job']['state'] == 'done' and t['locked'] == 78 and dev()['tune']['bands'] == '78' and [x['band'] for x in t['tried']] == [78, 41, 79, 28, 1, 3] and [x['band'] for x in t['tried'] if x['ok']] == [78, 41, 28, 1] and [x['band'] for x in t['tried'] if x['best']] == [78], [s['job'], t, sets])
    ok('信号优化：每个频段单独试过', sets == ['78', '41', '79', '28', '1', '3', '78'], sets)
    R.p.terminate(); R.p.wait(); R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err); time.sleep(.6); ok('重新启动后还记得锁了哪个', dv()['tune']['locked'] == 78, dv()['tune'])
    d = dev(); d['tune']['sig'].pop('78'); dev(tune=d['tune']); dev(links={**dev()['links'], 'zte_mwan2': False}); e = time.time() + 15    # 频段没了，5G 线路也跟着掉线
    while time.time() < e and dev()['tune']['bands'] != T0['bands']: time.sleep(.3)
    ok('锁的频段没信号了就自己改回全部', dev()['tune']['bands'] == T0['bands'] and dv()['tune']['locked'] == 0, [dev()['tune']['bands'], dv()['tune']])
    dev(links={**dev()['links'], 'zte_mwan2': True})
    dev(tune=T0); go('/dev/tune', wait=90); c, s = go('/dev/untune'); ok('手动改回全部频段', c == 200 and dev()['tune']['bands'] == T0['bands'] and s['tune']['locked'] == 0, [c, s.get('tune')])
    dev(tune={**T0, "sig": {}}); c, s = go('/dev/tune', wait=90); ok('都连不上就改回原样', s['job']['state'] == 'failed' and dev()['tune']['bands'] == T0['bands'] and s['tune']['locked'] == 0, [s['job'], dev()['tune']['bands']])
    dev(tune={**T0, "refuse": True}); c, s = go('/dev/tune', wait=90); ok('设备不接受就照实说', s['job']['state'] == 'failed' and '拒绝' in s['job']['error'], s['job']); dev(tune=T0)
    card(power=[]); c, s = go('/dev/redial'); ok('重拨射频', s['job']['state'] == 'done' and card()['power'] == ['radio1', 'radio0'] and card()['mode'] == 0, [s['job'], card()['power']])
    dev(net=False); c, s = go('/dev/redial'); ok('重拨后没网就照实说，射频是开着的', s['job']['state'] == 'failed' and card()['mode'] == 0, s['job']); dev(net=True)
    c, s = go('/dev/routes'); ok('重新整理线路', s['job']['state'] == 'done' and ['mwan3'] in dev()['calls'], s['job'])
    http(LP, '/dev/clients'); time.sleep(1.2); cl = http(LP, '/dev/clients')[1]['list']; m = {x['mac']: x for x in cl}; ok('每台设备的网速', len(cl) == 2 and 1.2e6 < m['02:00:00:00:00:01']['down'] < 1.8e6 and 8e4 < m['02:00:00:00:00:01']['up'] < 1.2e5 and m['a4:83:e7:11:22:33']['down'] == 0 and cl[0]['signal'] == -51 and cl[0]['rate'] == 1080.6, cl)
    # 访客当天
    http(LP, '/dev/guestday', {'on': True}); ok('访客网络今天有效', dv()['guest_today']); t = open(R.d + '/topflow.conf').read(); import re as _r; R.p.terminate(); R.p.wait(); open(R.d + '/topflow.conf', 'w').write(_r.sub(r'guest_off=\d+', 'guest_off=%d' % (time.time() - 7200), t)); R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err); time.sleep(2.5); ok('到时间自动关', not dev()['guest'] and not dv()['guest_today'], dev()['calls'][-3:])
    ok('重新启动后账本、记录、基站都在', ac(1)['plan'] == 10 * G and ac(1)['used'] >= 9 * G and len(http(LP, '/dev/log')[1]['log']) > 5 and len(http(LP, '/dev/log')[1]['cells']) >= 4, [dv()['accounts'], len(http(LP, '/dev/log')[1]['cells'])])
    R.p.terminate(); R.p.wait(); lj = json.load(open(R.d + '/ledger.json')); u1 = [a['used'] for a in lj['accounts']]; [a.update(start=a['start'] + 10000) for a in lj['accounts']]; json.dump(lj, open(R.d + '/ledger.json', 'w')); os.utime(R.d + '/ledger.json', (time.time() + 86400,) * 2)
    R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err); time.sleep(3); ok('开机时时钟还没校准，本期用量不清零', ac(1)['used'] >= 9 * G and ac(1)['plan'] == 10 * G, [u1, dv()['accounts']])
    ok('文件里没有卡号', not any(m['iccid'][:15] in open(os.path.join(w, f)).read() for w, _, fs in os.walk(R.d) for f in fs if f.endswith(('.json', '.conf', '.log')) for m in dev()['modems']))
    # 只读状态接口
    def shared():
        try: return http(29480, '/api/status')
        except OSError: return None
    ok('状态接口默认关着', shared() is None); http(LP, '/dev/share', {'on': True}); r = shared(); j = json.dumps(r, ensure_ascii=False); ok('打开后能读，没有隐私', r and r[0] == 200 and [l['id'] for l in r[1]['links']] == ['5G', '4G1', '4G2'] and r[1]['battery_percent'] == 77 and not any(w in j for w in ('8986', 'SECRET', 'Secret', '32:03')), r)
    ok('只给这一页', http(29480, '/dev')[0] == 404 and http(29480, '/api/status', {})[0] == 404); http(LP, '/dev/share', {'on': False}); time.sleep(.3); ok('能关掉', shared() is None)
    # 换回原厂界面：没有脚本或不是这台设备时不动
    ok('没有原厂界面就不切', http(LP, '/dev/factory', {})[0] == 409 and http(LP, '/dev/ssh', {'on': True})[0] == 409)
    http(LP, '/dev/clear', {'what': 'log'}); http(LP, '/dev/clear', {'what': 'cells'}); r = http(LP, '/dev/log')[1]; ok('能清除', len(r['log']) <= 1 and len(r['cells']) <= 3, r)
    # 测速
    sp = subprocess.Popen([sys.executable, HERE + '/fake_speed.py', '29466', '160', '40']); time.sleep(.6); spd = lambda **k: http(29466, '/test/' + urllib.parse.quote(json.dumps(k)))[1]
    c, s = go('/dev/speed', {}); v = s['speed']; ok('测速：下载、上传、延迟', s['job']['state'] == 'done' and 130 < v['down'] < 190 and 30 < v['up'] < 55 and 0 <= v['ping'] < 50 and v['jitter'] < 60 and v['colo'] == 'HKG' and v['country'] == 'HK' and v['line'] == '' and v['at'] > 0, [s['job'], v])
    c, s = go('/dev/speed', {'id': '5G', 'on': True}); ok('只测 5G，省流量', s['job']['state'] == 'done' and s['speed']['line'] == '5G' and s['speed']['used'] < 66e6, [s['job'], s['speed']])
    r = http(LP, '/stats?part=speeds')[1]['list']; ok('测速记进测速记录', len(r) >= 2 and r[0]['id'] == '5G' and r[1]['id'] == '全部' and r[0]['down'] > 100, r[:2])
    h = spd()['heads']; ok('上传按固定长度发', h and all(x.get('content-length') == '25000000' and 'transfer-encoding' not in x and 'expect' not in x for x in h), h[:1])
    http(LP, '/dev/speed', {}); time.sleep(.8); r = http(LP, '/dev/scan', {}); ok('测速时别的要等，可以停', r[0] == 409 and http(LP, '/dev/stop', {})[0] == 200); c, s = go('/dev/stop'); ok('停下', s['job']['state'] == 'failed' and s['job']['error'] == '已停止', s['job'])
    time.sleep(.3); ok('停下后没有剩下的程序', subprocess.run(['pgrep', '-f', 'curl.*29466'], capture_output=True).returncode == 1)
    spd(code=429); c, s = go('/dev/speed', {}); ok('服务器不给测', s['job']['state'] == 'failed' and '过于频繁' in s['job']['error'], s['job']); spd(code=0); sp.kill(); sp.wait(); c, s = go('/dev/speed', {}); ok('连不上服务器', s['job']['state'] == 'failed' and '无法连接' in s['job']['error'], s['job'])
    c, s = go('/dev/speed', {'id': '4G2'}); ok('没联网的卡', '未联网' in s['job']['error'] or '已关' in s['job']['error'], s['job']); ok('SIM 卡不存在', go('/dev/speed', {'id': 'x'})[0] == 404)
    ok('不对的数字', go('/dev/plan', {'bytes': -1, 'on': True})[0] == 400 and go('/dev/plan', {'bytes': 0, 'on': True})[0] == 400 and go('/dev/line', {'id': 'x', 'on': True})[0] == 404 and go('/dev/line', {'id': '4G1'})[0] == 404)
# 网络数据
import struct
def dns_answer(name, ip):
    q = b''.join(bytes([len(x)]) + x.encode() for x in name.split('.')) + b'\0'
    return struct.pack('>HHHHHH', 7, 0x8180, 1, 1, 0, 0) + q + struct.pack('>HH', 1, 1) + b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 60, 4) + bytes(int(x) for x in ip.split('.'))
CT = 'ipv4     2 tcp      6 {left} ESTABLISHED src={s} dst={d} sport={p} dport=443 packets=10 bytes={u} src={d} dst=10.0.0.2 sport=443 dport={p} packets=20 bytes={dn} [ASSURED] mark=0 zone=0 use=2\n'
left = 7440
def ct(*rows):
    global left; left -= 7        # the time left goes down all the while, as in the kernel's table
    open(R.d + '/conntrack', 'w').write(''.join(CT.format(left=left, s=a, d=b, p=c, u=u, dn=dn) for a, b, c, u, dn in rows))
st = lambda q: http(LP, '/stats?' + q)[1]
def until(f, t=8):
    e = time.time() + t
    while time.time() < e:
        try:
            if f(): return True
        except (KeyError, IndexError, TypeError): pass
        time.sleep(.2)
    return False
with Run() as R:
    [open(R.d + f'/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    ct(('192.168.0.101', '1.2.3.4', 50000, 1000, 50000), ('192.168.0.101', '5.6.7.8', 50001, 500, 500)); time.sleep(1.2)
    open(R.d + '/dns0.bin', 'wb').write(dns_answer('v26.douyinvod.com', '1.2.3.4')); time.sleep(.5)
    ct(('192.168.0.101', '1.2.3.4', 50000, 3000, 2050000), ('192.168.0.101', '5.6.7.8', 50001, 600, 1500), ('192.168.0.50', '9.9.9.9', 40000, 0, 0))
    ok('按设备统计：下行上行', until(lambda: st('part=rank&per=today')['devices'][0]['down'] == 2001000), st('part=rank&per=today'))
    for _ in range(4): ct(('192.168.0.101', '1.2.3.4', 50000, 3000, 2050000), ('192.168.0.101', '5.6.7.8', 50001, 600, 1500), ('192.168.0.50', '9.9.9.9', 40000, 0, 0)); time.sleep(.6)
    ok('没有新流量就不再增加', st('part=rank&per=today')['devices'][0]['down'] == 2001000, st('part=rank&per=today'))
    V6 = 'ipv6     10 tcp      6 {left} ESTABLISHED src={s} dst={d} sport=50009 dport=443 packets=10 bytes={u} src={d} dst={s} sport=443 dport=50009 packets=20 bytes={dn} [ASSURED] mark=0 zone=0 use=2\n'
    S6, D6 = '240e:0360:0001:0002:0000:0000:0000:0005', '2409:8c00:0000:0000:0000:0000:0000:0007'
    q6 = b''.join(bytes([len(x)]) + x.encode() for x in 'v6.bilivideo.com'.split('.')) + b'\0'; import socket as _s
    open(R.d + '/dns1.bin', 'wb').write(struct.pack('>HHHHHH', 7, 0x8180, 1, 1, 0, 0) + q6 + struct.pack('>HH', 28, 1) + b'\xc0\x0c' + struct.pack('>HHIH', 28, 1, 60, 16) + _s.inet_pton(_s.AF_INET6, D6))
    open(R.d + '/neigh6', 'w').write('fe80::1 lladdr 32:03:f1:e9:5c:ab REACHABLE\n240e:360:1:2::5 lladdr 32:03:F1:E9:5C:AB REACHABLE\n240e:360:1:2::6  FAILED\n'); time.sleep(.5)
    old4 = open(R.d + '/conntrack').read()
    for _ in range(6): left -= 7; open(R.d + '/conntrack', 'w').write(old4 + V6.format(left=left, s=S6, d=D6, u=400, dn=700000) + V6.format(left=left, s='240e:0360:0001:0002:0000:0000:0000:0001', d=D6, u=1, dn=99)); time.sleep(.6)
    s = st('part=sites'); n = {x['name']: x for x in s['today']}; d = st('part=rank&per=today')['devices'][0]; ok('IPv6 的流量也算到这台设备和网站', d['down'] == 2701000 and d['up'] == 2500 and any(x['down'] == 700000 and '未识别' not in x['name'] for x in s['today']), [d, s['today']])
    d = st('part=rank&per=today')['devices'][0]; ok('设备名字、地址、占比', d['name'] == 'Secret' and d['up'] == 2500 and d['share'] == 100 and d['online'], d)
    s = st('part=sites'); n = {x['name']: x for x in s['today']}; ok('按网站和应用：认出抖音', n['抖音']['down'] == 2000000 and n['未识别的网站']['down'] == 1000 and s['counting'] == 1, s['today'])
    m = dev()['modems']; m[0]['rx'] += 3 << 30; m[0]['tx'] += 1 << 30; dev(modems=m)
    ok('按卡统计：今天和累计', until(lambda: st('part=summary')['cards'][0]['today'][0] >= 3 << 30), st('part=summary')['cards'][0])
    s = st('part=summary'); ok('三张卡合计', s['all']['total'][0] >= 3 << 30 and s['all']['month'][1] >= 1 << 30, s['all'])
    r = st('part=rank&per=total'); ok('卡的排行，用得多的在前', r['cards'][0]['id'] == '5G' and r['cards'][0]['share'] > 90, r['cards'])
    c = st('part=card&id=5G'); ok('24 小时、30 天、12 个月', len(c['hours']) == 24 and len(c['days']) == 30 and len(c['months']) == 12 and c['hours'][-1][1] >= 3 << 30, [len(c['hours']), c['hours'][-1]])
    m[0]['rx'] = 100; m[0]['secs'] = 1; dev(modems=m); time.sleep(1); ok('重新拨号后计数从头算，不会变少', st('part=summary')['cards'][0]['total'][0] >= 3 << 30)
    # 设备详情、上限
    d = st('part=device&mac=32%3A03%3Af1%3Ae9%3A5c%3Aab'); ok('设备详情', d['name'] == 'Secret' and d['today'][0] == 2701000 and len(d['days']) == 30 and d['sites_today'][0]['name'] == '抖音', d)
    ok('上限至少 1 MB', http(LP, '/stats/cap', {'mac': '32:03:f1:e9:5c:ab', 'per': 'day', 'bytes': 10})[0] == 400)
    c, _ = http(LP, '/stats/cap', {'mac': '32:03:f1:e9:5c:ab', 'per': 'day', 'bytes': 1048576}); ok('超过每天上限就限速', c == 200 and until(lambda: st('part=device&mac=32%3A03%3Af1%3Ae9%3A5c%3Aab')['cap']['capped']), st('part=device&mac=32%3A03%3Af1%3Ae9%3A5c%3Aab')['cap'])
    http(LP, '/stats/cap', {'mac': '32:03:f1:e9:5c:ab', 'per': '', 'bytes': 0}); ok('改成不限就恢复', not st('part=device&mac=32%3A03%3Af1%3Ae9%3A5c%3Aab')['cap']['capped'])
    # 新设备
    ok('第一次看到的设备不算新的', until(lambda: st('part=summary')['news'] == [], 3))
    dev(clients=[{"mac": "32:03:f1:e9:5c:ab", "name": "Secret", "ip": "192.168.0.101"}, {"mac": "AA:BB:CC:00:11:22", "name": "Guest-Phone", "ip": "192.168.0.50"}])
    ok('新设备连上有提醒', until(lambda: st('part=summary')['news'][0]['mac'] == 'aa:bb:cc:00:11:22'), st('part=summary')['news'])
    ok('提醒进日志', any('新设备' in x['text'] for x in http(LP, '/dev/log')[1]['log']))
    http(LP, '/stats/ack', {}); ok('知道了就收起', st('part=summary')['news'] == [])
    # 质量和自动选线
    open(R.d + '/q0', 'w').write('-1 100'); open(R.d + '/q1', 'w').write('40 0'); open(R.d + '/q2', 'w').write('60 0')
    ok('5G 连续不好就换到好的卡', until(lambda: st('part=summary')['failover']['id'] == '4G1', 10), st('part=summary')['failover'])
    ok('换线进日志', any('切换至卡 2' in x['text'] for x in http(LP, '/dev/log')[1]['log']))
    q = st('part=quality'); ok('断网记录：哪张卡、还没好、原因', q['outages'][0]['id'] == '5G' and q['outages'][0]['going'] and q['outages'][0]['why'], q['outages'][:1])
    open(R.d + '/q0', 'w').write('30 0'); ok('5G 好了再换回来', until(lambda: st('part=summary')['failover']['line'] == -1, 12), st('part=summary')['failover'])
    q = st('part=quality'); ok('断网记录结束', not q['outages'][0]['going'] and q['outages'][0]['end'] > q['outages'][0]['start'], q['outages'][:1])
    s = st('part=summary'); ok('可用率与延迟', 0 < s['quality'][0]['avail'] < 100 and s['quality'][1]['avail'] > 90 and s['quality'][1]['rtt'] == 40, s['quality'])
    ok('24 小时曲线', len(q['cards'][0]['minutes']) == 288 and q['cards'][1]['minutes'][-1][0] == 40 and len(q['cards'][0]['week']) == 168, q['cards'][1]['minutes'][-1])
    http(LP, '/stats/failover', {'on': False}); open(R.d + '/q0', 'w').write('-1 100'); time.sleep(2); ok('关掉自动选线就不换', st('part=summary')['failover']['line'] == -1 and not st('part=summary')['failover']['on'])
    http(LP, '/stats/failover', {'on': True}); open(R.d + '/q0', 'w').write('30 0')
    # 谁能当替补
    fo = lambda: st('part=summary')['failover']
    ok('没分流时两张卡都能当替补', [c['use'] for c in fo()['cards']] == [False, True, True] and '切换至卡 2' in fo()['cards'][0]['down'], fo()['cards'])
    ok('只有卡 2 和卡 3 能设', http(LP, '/stats/failover', {'card': '5G', 'use': True})[0] == 400)
    http(LP, '/stats/failover', {'card': '4G1', 'use': False}); ok('卡 2 不当替补', not fo()['cards'][1]['use'] and fo()['cards'][1]['own'] and '切换至卡 3' in fo()['cards'][0]['down'], fo()['cards'])
    open(R.d + '/q0', 'w').write('-1 100'); ok('卡 1 不好时跳过卡 2，换到卡 3', until(lambda: fo()['id'] == '4G2', 10), fo())
    http(LP, '/stats/failover', {'card': '4G1', 'use': True}); http(LP, '/stats/failover', {'card': '4G2', 'use': False}); ok('正在用的卡不让当了，马上换走', fo()['id'] == '4G1', fo())
    http(LP, '/stats/failover', {'card': '4G1', 'use': False}); ok('都不让当就等卡 1 自己恢复', fo()['line'] == -1 and '无备用卡' in fo()['cards'][0]['down'], fo())
    for c in ('4G1', '4G2'): http(LP, '/stats/failover', {'card': c})
    ok('不带 use 就回到默认', not any(c['own'] for c in fo()['cards']) and fo()['cards'][1]['use'], fo()['cards'])
    open(R.d + '/q0', 'w').write('30 0'); until(lambda: fo()['line'] == -1, 12)
    # 基站
    c = st('part=cells')['cells']; ok('基站排行：信号、延迟、时间', len(c) >= 3 and any(x['id'] == '5G' and x['minutes'] > 0 and x['rtt'] > 0 for x in c), c[:2])
    k = next((x for x in c if x['lockable']), None); ok('5G 的基站能锁', k is not None, c[:3])
    # 导出
    e = st('/stats/export?what=devices'.split('?')[1]) if False else http(LP, '/stats/export?what=devices')[1]; ok('导出设备流量', e['ok'] and 'Secret' in e['csv'] and e['csv'].startswith('date,device'), e)
    ok('导出断网记录、质量、基站', all(http(LP, '/stats/export?what=' + w)[1]['ok'] for w in ('outages', 'quality', 'signal', 'cells', 'speeds', 'sites', 'cards')) and not http(LP, '/stats/export?what=x')[1]['ok'])
    # 屏幕页面
    p = st('/stats/screen?page=rank'.split('?')[1]) if False else http(LP, '/stats/screen?page=rank')[1]; ok('屏幕：设备排行', 'Secret' in p['html'] and len(p['acts']) >= 7, p)
    http(LP, '/stats/view', {'kind': 'card'}); p = http(LP, '/stats/screen?page=rank')[1]; ok('屏幕：卡排行', '三张卡合计' in p['html'] and '卡 1' in p['html'] and '5G' not in p['html'])
    http(LP, '/stats/view', {'kind': 'site'}); p = http(LP, '/stats/screen?page=rank')[1]; ok('屏幕：网站排行', '抖音' in p['html'])
    ok('屏幕：其他页', all(len(http(LP, '/stats/screen?page=' + x)[1]['html']) > 50 for x in ('traffic0', 'traffic2', 'month', 'quality', 'signal', 'speeds', 'hub', 'nbr')))
    http(LP, '/stats/view', {'mac': '32:03:f1:e9:5c:ab'}); p = http(LP, '/stats/screen?page=device')[1]; ok('屏幕：设备详情和上限', 'Secret' in p['html'] and '每天 2 GB' in p['html'], p['html'][:300])
    ok('名字里的符号不会弄乱页面', '<script' not in json.dumps(p))
    # 定时测速
    hr = time.localtime().tm_hour; c, _ = http(LP, '/stats/sched', {'on': True, 'hour': hr}); ok('定时测速到点就测', c == 200 and until(lambda: dv()['job']['kind'] == 'speed', 6), dv()['job'])
    until(lambda: dv()['job']['state'] != 'running', 30); http(LP, '/stats/sched', {'on': False})
    ok('时间无效', http(LP, '/stats/sched', {'hour': 30})[0] == 400)
    # 重新启动、跨天
    tot = st('part=summary')['cards'][0]['total'][0]; R.p.terminate(); R.p.wait(); R.p = subprocess.Popen([BIN, str(LP)], env=R.env, stderr=R.err); time.sleep(.8)
    ok('重新启动后数据都在', st('part=summary')['cards'][0]['total'][0] == tot and st('part=rank&per=total')['devices'][0]['name'] == 'Secret' and len(st('part=quality')['outages']) >= 1, st('part=summary')['cards'][0])
    open(R.d + '/clock', 'w').write(str(86400 + 3600)); time.sleep(1.2)
    r = st('part=rank&per=today'); s = st('part=summary'); ok('第二天：今天从零算，累计还在', not r['devices'] and s['cards'][0]['today'] == [0, 0] and s['cards'][0]['yday'][0] >= 3 << 30 and s['cards'][0]['total'][0] == tot, [r, s['cards'][0]])
    http(LP, '/stats/reset', {'what': 'cards'}); ok('累计能清零，清零前的数留在日志', st('part=summary')['cards'][0]['total'] == [0, 0] and any('清零' in x['text'] for x in http(LP, '/dev/log')[1]['log']))
    ok('不知道清什么', http(LP, '/stats/reset', {'what': 'x'})[0] == 400)
    os.remove(R.d + '/clock')

print('失败', bad); sys.exit(bool(bad))
