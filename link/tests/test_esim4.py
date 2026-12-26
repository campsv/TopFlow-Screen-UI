#!/usr/bin/env python3
"""卡 2、卡 3 的 eSIM 管理：经 4G 模块的 AT 口读写 SIM 卡。   test_esim4.py LINKD"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29500, 29501; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:1200], flush=True)
def http(port, path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', None if body is None else json.dumps(body).encode()), timeout=60) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
own = lambda **k: http(DP, '/test/' + urllib.parse.quote(json.dumps(k)))[1]           # card 1 and the operators' server
card = lambda l, **k: http(DP, f'/test4/{l - 1}/' + urllib.parse.quote(json.dumps(k)))[1]
log = lambda: [x['text'] for x in http(LP, '/dev/log')[1]['log']]
LINE = {1: '5G', 2: '4G1', 3: '4G2'}
def st(l): return http(LP, '/esim?line=' + LINE[l])[1]
def until(f, s=12):
    e = time.time() + s
    while time.time() < e:
        try:
            if f(): return True
        except OSError: pass
        time.sleep(.05)
    return False
def done(l, wait=20, states=('done', 'failed', 'cancelled')): until(lambda: st(l)['job']['state'] in states, wait); return st(l)
def do(l, path, wait=20, **b):
    c, r = http(LP, '/esim/' + path, {'line': LINE[l], **b})
    return done(l, wait) if c == 200 else {'job': {'state': f'http {c}', 'error': r.get('error') or r}, 'card': '', 'profiles': []}
def install(l, code, accept=True, **b):
    s = do(l, 'download', code=code, wait=.01, **b); done(l, states=('confirm', 'failed'))
    if st(l)['job']['state'] == 'confirm': http(LP, '/esim/answer', {'line': LINE[l], 'accept': accept})
    return done(l)
on = lambda s: [p['iccid'] for p in s['profiles'] if p['enabled']]
ids = lambda s: [p['iccid'] for p in s['profiles']]
M = {2: '8986021234567890124', 3: '8986031234567890125'}; X = {2: '8985200000000000222', 3: '8985200000000000333'}; EID = {2: '89049032000002000000022222222222', 3: '89049032000003000000033333333333'}
d = tempfile.mkdtemp(); s = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
env = dict(os.environ, LINK_QMI_DIR=d, LINK_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', LINK_QUICK='1', LINK_HOME=d)
start = lambda: subprocess.Popen([BIN, str(LP)], stderr=open(d + '/err', 'a'), env=env)
until(lambda: http(DP, '/state')); p = start(); until(lambda: http(LP, '/version'))
try:
    o = own(); r = http(LP, '/esim/scan', {})[1]; r = done(1)
    ok('不写哪张卡就是卡 1（旧版 App）', r['line'] == '5G' and r['eid'] == o['eid'] and http(LP, '/esim')[1]['eid'] == o['eid'] and not card(2)['ats'] and not card(3)['ats'], r)
    ok('没有的卡', http(LP, '/esim?line=4G3')[0] == 404 and http(LP, '/esim/scan', {'line': '4G3'})[0] == 404 and http(LP, '/esim/cancel', {'line': 'x'})[0] == 404)
    for l in (2, 3):
        ok(f'卡 {l}：没读过不能改', http(LP, '/esim/enable', {'line': LINE[l], 'iccid': X[l]})[0] == 409)
        r = do(l, 'scan'); ok(f'卡 {l}：读出自己的卡和列表', r['card'] == 'euicc' and r['eid'] == EID[l] and on(r) == [M[l]] and X[l] in ids(r) and r['writable'] and r['free'] == 412000 and r['job']['line'] == LINE[l], r)
        ok(f'卡 {l}：让模块开通道', set(card(l)['used']) == {'ccho'}, card(l)['used'])
    r = st(1); ok('三张卡各记各的', r['eid'] == o['eid'] and [x['card'] for x in r['lines']] == ['euicc'] * 3, r['lines'])
    ok('卡 2 的 eSIM 不能在卡 3 上操作', http(LP, '/esim/enable', {'line': '4G2', 'iccid': X[2]})[0] == 404)
    ok('使用中的不能删', http(LP, '/esim/delete', {'line': '4G1', 'iccid': M[2]})[0] == 409)
    r = do(2, 'rename', iccid=X[2], name='亚洲'); ok('卡 2：改名', [q['nickname'] for q in r['profiles']] == ['', '亚洲'], r['job'])
    r = do(2, 'enable', iccid=X[2]); k = card(2)
    ok('卡 2：切换，模块跟上，不断电', r['job']['state'] == 'done' and on(r) == [X[2]] and k['modem'] == X[2] and not k['power'] and not r['reboot_needed'], [r['job'], k['power']])
    ok('卡 2：两条通知已发出', [x['op'] for x in r['sent']] == ['enable', 'disable'] and not r['receipts'] and not st(3)['sent'] and not st(1)['sent'], r['sent'])
    ok('卡 1、卡 3 没有动', on(st(1)) == ['8986011234567890123'] and card(3)['modem'] == M[3] and not own()['power'])
    ok('记录写明是哪张卡', any('卡 2 已切换到 eSIM 亚洲' in t for t in log()), log()[:3])
    # 模块没有跟上：射频关、开一次
    card(3, follow=False, cycle=True, ats=[]); r = do(3, 'enable', iccid=X[3]); k = card(3)
    ok('卡 3：模块没跟上，重新上电后生效', r['job']['state'] == 'done' and on(r) == [X[3]] and k['power'] == ['0', '1'] and k['modem'] == X[3], [r['job'], k['power']])
    card(3, cycle=False, power=[]); r = do(3, 'enable', iccid=M[3]); ok('卡 3：还不行就请重新启动', r['job']['state'] == 'failed' and '重新启动设备后生效' in r['job']['error'] and r['reboot_needed'] and on(r) == [M[3]] and card(3)['power'] == ['0', '1'], r['job'])
    card(3, follow=True, power=[], modem=M[3]); r = do(3, 'scan'); ok('卡 3：跟上后提醒消失', not r['reboot_needed'] and r['writable'], r)
    # 模块一直报旧卡号，但号码已经换了
    card(3, silent=True); r = do(3, 'scan'); ok('模块不报卡号也能管理', r['writable'], r); r = do(3, 'enable', iccid=X[3]); ok('不报卡号时按 IMSI 判断已切换', r['job']['state'] == 'done' and not card(3)['power'], [r['job'], card(3)['power']]); card(3, silent=False)
    # 下载
    r = install(2, 'LPA:1$sm.example.com$GOOD'); ok('卡 2：下载', r['job']['state'] == 'done' and '8944110000000000999' in ids(r) and r['sent'][0]['op'] == 'install', r['job'])
    ok('卡 2：只装在卡 2', '8944110000000000999' not in ids(do(1, 'scan')) + ids(do(3, 'scan')))
    n = len(st(2)['profiles']); r = install(2, 'LPA:1$sm.example.com$DUP', accept=False); ok('卡 2：确认时取消', r['job']['state'] == 'cancelled' and len(r['profiles']) == n, r['job'])
    r = install(3, 'LPA:1$sm.example.com$CC1$$1', confirm='1234'); ok('卡 3：带确认码下载', r['job']['state'] == 'done' and '8944110000000000999' in ids(r), r['job'])
    http(LP, '/esim/download', {'line': '4G1', 'code': 'LPA:1$sm.example.com$DUP'}); done(2, states=('confirm',))
    ok('同时只做一件事', http(LP, '/esim/scan', {'line': '4G2'})[0] == 409 and http(LP, '/esim/scan', {})[0] == 409)
    for a, b in (('scan', {'id': '4G1'}), ('card', {'id': '4G1', 'on': False})):
        http(LP, '/dev/' + a, b); until(lambda: http(LP, '/dev')[1]['job']['state'] in ('done', 'failed')); q = http(LP, '/dev')[1]
        ok('操作 eSIM 期间不' + {'scan': '搜网', 'card': '关闭这张卡'}[a], q['job']['state'] == 'failed' and '正在操作 eSIM' in q['job']['error'] and q['lines'][1]['on'], q['job'])
    http(LP, '/esim/answer', {'accept': False}); done(2)
    r = do(2, 'delete', iccid='8944110000000000999'); ok('卡 2：删除并通知运营商', r['job']['state'] == 'done' and '8944110000000000999' not in ids(r) and r['sent'][0]['op'] == 'delete', r['job'])
    # 通知
    own(offline=1); r = do(2, 'enable', iccid=M[2]); ok('没网：切换成功，通知留在卡 2', r['job']['state'] == 'done' and r['receipts'] == 2 and st(3)['receipts'] == 0 and r['retry_in'] > 0, [r['job'], r['receipts']])
    p.terminate(); p.wait(); own(offline=0); p = start(); until(lambda: http(LP, '/version'))
    ok('重启后自动补发卡 2 的通知', until(lambda: not card(2)['receipts'], 25) and until(lambda: [x['op'] for x in st(2)['sent']][:2] == ['enable', 'disable']), [card(2)['receipts'], st(2)['sent'][:2]])
    ok('重启后卡 3 的记录还在', st(3)['sent'] and st(3)['card'] == 'unknown' and not st(1)['sent'], st(3)['sent'])
    b = st(2)['sent'][0]; ok('已发送的只能在它的卡上再发', http(LP, '/esim/notify', {'line': '4G2', 'sent': b['id']})[0] == 404); r = do(2, 'notify', sent=b['id']); ok('再发一次', r['job']['state'] == 'done', r['job'])
    # 模块的脾气
    card(2, ccho='refused', used=[], stale=0); time.sleep(1.3); r = do(2, 'scan'); ok('不许 AT+CCHO 时用 AT+CSIM 自己开通道', r['card'] == 'euicc' and r['writable'] and card(2)['used'][-1] == 'csim', [r['card'], r['message'], card(2)['used']])
    r = do(2, 'enable', iccid=X[2]); ok('AT+CSIM 也能切换', r['job']['state'] == 'done' and on(r) == [X[2]], r['job']); r = install(2, 'LPA:1$sm.example.com$GOOD'); ok('AT+CSIM 也能下载', r['job']['state'] == 'done', r['job'])
    card(2, csim='refused', stale=0); time.sleep(1.3); r = do(2, 'scan'); ok('都不许：说明是模块拒绝，附原话', r['job']['state'] == 'failed' and '卡 2 的模块拒绝读取 SIM 卡（ERROR）' in r['message'], r['message'])
    card(2, csim='ok', ccho='ok', quotes=True); r = do(2, 'scan'); ok('要引号的模块也行', r['card'] == 'euicc' and len(r['profiles']) == 3, [r['card'], r['message']]); card(2, quotes=False); time.sleep(1.3); r = do(2, 'scan'); ok('不要引号的也行', r['card'] == 'euicc', r['message'])
    card(2, csim='ok', ccho='ok', gather=True, stale=0); r = do(2, 'scan'); ok('模块自己收完长回答', r['card'] == 'euicc' and len(r['profiles']) == 3, [r['card'], r['message']])
    card(2, gather=False, longest=130); r = do(2, 'scan'); ok('一次只能传 128 字节也读得到', r['card'] == 'euicc' and len(r['profiles']) == 3, [r['card'], r['message']]); r = do(2, 'delete', iccid='8944110000000000999'); ok('小块也能删除', r['job']['state'] == 'done', r['job']); card(2, longest=262)
    card(2, chmax=0, ccho='refused'); time.sleep(1.3); r = do(2, 'scan'); ok('通道占满', r['card'] == 'full' and '卡 2 将断开' in r['message'], r['message']); card(2, chmax=3, ccho='ok', power=[]); r = do(2, 'scan', power=True); ok('卡 2：重新上电', r['card'] == 'euicc' and card(2)['power'] == ['0', '1'] and not own()['power'], [r['job'], card(2)['power']])
    time.sleep(1.4); ok('不用时把通道还给卡', card(2)['channels'] == 0 and card(3)['channels'] == 0, [card(2)['channels'], card(3)['channels']])
    # 不能动的卡
    card(3, src='1', ats=[]); r = do(3, 'scan'); ok('内置卡：不读不碰', r['card'] == 'builtin' and '请先将卡 3 切换为实体卡' in r['message'] and not card(3)['ats'], [r['message'], card(3)['ats']])
    card(3, src=''); r = do(3, 'scan'); card(3, src='0')
    card(2, kind='plain'); r = do(2, 'scan'); ok('普通 SIM 卡', r['card'] == 'ordinary' and r['job']['state'] == 'done', r['message'])
    card(2, kind='none'); r = do(2, 'scan'); ok('没插卡', r['card'] == 'none' and '卡 2 未插卡' in r['message'], r['message']); card(2, kind='euicc')
    m = dev()['mods']; m['1']['net']['noat'] = 1; dev(mods=m); r = do(2, 'scan'); ok('模块没有回答', '卡 2 的模块无响应' in r['message'], r['message']); m['1']['net']['noat'] = 0; dev(mods=m)
    do(2, 'scan'); card(2, modem='8986000000000000000'); card(2, eid='89049032000009000000099999999999'); r = do(2, 'scan'); ok('卡和模块对不上时只能看', r['card'] == 'euicc' and not r['writable'], r)
    card(2, modem=(on(r) or [''])[0]); r = do(2, 'scan'); card(2, eid=EID[2]); r = do(2, 'delete', iccid=M[2]); ok('换了张卡就不动它', r['job']['state'] == 'failed' and '已更换' in r['job']['error'] and M[2] in [x[0] for x in card(2)['profiles']], r['job'])
    # 切换后没有数据：上一张 eSIM 的手动选网不留给它
    do(3, 'scan'); a, b = (M[3], X[3]) if on(st(3)) == [X[3]] else (X[3], M[3])
    m = dev()['mods']; m['2']['net'].update(mode=1, plmn='46000'); dev(mods=m); until(lambda: http(LP, '/dev')[1]['selects'][2]['manual'], 20)
    r = do(3, 'enable', iccid=a); ok('切换后原来手动选的网络不可用', r['job']['state'] == 'done' and dev()['mods']['2']['net']['plmn'] == '', [r['job'], dev()['mods']['2']['net']])
    ok('自动恢复自动选网，数据接通', until(lambda: dev()['mods']['2']['net']['mode'] == 0 and dev()['links']['zte_mwan3'], 45) and any('卡 3 已更换 eSIM，恢复自动选网' in t for t in log()), [log()[:4], dev()['links']])
    ok('签名内容不外传，文件只有 root 能读', 'body' not in json.dumps(st(2)) and os.stat(d + '/esim_notes.json').st_mode & 0o777 == 0o600)
    ok('不调用设备没有的接口', not dev()['wrong'], dev()['wrong'])
finally:
    p.terminate(); p.wait(); s.kill(); s.wait(); e = open(d + '/err').read(); ok('服务程序没有报内存错误', not e, e); shutil.rmtree(d)
print(f'{bad} 处失败'); sys.exit(bad > 0)
