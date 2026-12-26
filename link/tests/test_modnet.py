#!/usr/bin/env python3
"""卡 2、卡 3：手动搜网、选网、APN，以及模块网页不干活、串口不答、网络拒绝、APN 不能用的时候。   test_modnet.py LINKD"""
import json, os, shutil, stat, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29480, 29481; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:1200], flush=True)
def http(port, path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', None if body is None else json.dumps(body).encode()), timeout=60) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
sim = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
def mod(n, part=None, **k):
    m = sim()['mods']; (m[n][part] if part else m[n]).update(k); return sim(mods=m)['mods'][n]
def until(f, s=10):
    e = time.time() + s
    while time.time() < e:
        if f(): return True
        time.sleep(.1)
    return False
dev = lambda: http(LP, '/dev')[1]; sel = lambda i: dev()['selects'][i]; apn = lambda c: http(LP, '/dev/apn?card=' + c)[1]
def do(path, body, most=60):
    c, r = http(LP, '/dev/' + path, body)
    if c != 200: return c, r
    e = time.time() + most
    while time.time() < e:
        j = dev()['job']
        if j['state'] != 'running': return j['state'], j
        time.sleep(.05)
    return 'late', j
env = lambda: dict(os.environ, LINK_QMI_DIR=d, LINK_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', LINK_QUICK='1', LINK_HOME=d)
d = tempfile.mkdtemp(); s = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
def start():
    p = subprocess.Popen([BIN, str(LP)], stderr=open(d + '/err', 'a'), env=env()); until(lambda: up(LP)); return p
def up(port):
    try: return http(port, '/version' if port == LP else '/state')[0] == 200
    except OSError: return False
until(lambda: up(DP)); p = start()
try:
    ok('/dev 给出三张卡的选网', [x['id'] for x in dev()['selects']] == ['5G', '4G1', '4G2'] and dev()['select']['list'] == [])
    # —— 搜网
    c, j = do('scan', {'id': '4G1'}); l = sel(1)['list']; ok('卡 2 搜到网络', c == 'done' and j['line'] == '4G1' and [(n['plmn'], n['rat'], n['state']) for n in l] == [('46000', '7', 2), ('46001', '7', 1), ('46011', '7', 3)], (j, l))
    ok('其他卡的列表不受影响', not sel(0)['list'] and not sel(2)['list'] and not any(x[1] == 'nwinfo_manual_scan' for x in sim()['calls'] if len(x) > 1))
    ok('没搜过的卡不能选', do('pick', {'id': '4G2', 'plmn': '46001', 'rat': '7'})[0] == 404)
    c, j = do('pick', {'id': '4G1', 'plmn': '46001', 'rat': '7'}); o = [x for x in sim()['mods']['1']['orders'] if isinstance(x, dict) and x['goformId'] == 'SET_NETWORK']; ok('卡 2 手动注册', c == 'done' and sel(1)['manual'] == 1 and [n['state'] for n in sel(1)['list']] == [1, 2, 3] and o[-1]['nSubrat'] == '1' and sim()['mods']['1']['net']['plmn'] == '46001', (j, o))
    ok('卡 1、卡 3 仍是自动', sel(0)['manual'] != 1 and sel(2)['manual'] != 1)
    c, j = do('pick', {'id': '4G1'}); ok('恢复自动', c == 'done' and sel(1)['manual'] == 0 and sim()['mods']['1']['net']['mode'] == 0, j)
    c, j = do('pick', {'id': '4G1', 'plmn': '46011', 'rat': '7'}); ok('被拒后恢复自动并说明', c == 'failed' and '拒绝注册，已恢复自动' in j['error'] and sel(1)['manual'] == 0 and sim()['links']['zte_mwan4'], j)
    mod('1', 'net', deaf=1, contents='', seq=[], status='', orders=[]); c, j = do('scan', {'id': '4G1'}); ok('网页收下却不干活时改用串口搜', c == 'done' and len(sel(1)['list']) == 3 and 'AT+COPS=?' in sim()['mods']['1']['orders'], j)
    c, j = do('pick', {'id': '4G1', 'plmn': '46001', 'rat': '7'}); ok('选网也改用串口', c == 'done' and sel(1)['manual'] == 1 and sim()['mods']['1']['net']['plmn'] == '46001', j)
    c, j = do('pick', {'id': '4G1'}); ok('恢复自动也改用串口', c == 'done' and sim()['mods']['1']['net']['mode'] == 0, j); mod('1', 'net', deaf=0)
    mod('2', 'net', noat=1); c, j = do('scan', {'id': '4G2'}); c2, j2 = do('pick', {'id': '4G2', 'plmn': '46001', 'rat': '7'}); ok('串口不答时只用网页也行', c == c2 == 'done' and sel(2)['manual'] == 1, (j, j2)); do('pick', {'id': '4G2'})
    mod('2', 'net', deaf=1, contents='', seq=[], status=''); c, j = do('scan', {'id': '4G2'}); ok('两种方式都不行时报错', c == 'failed' and '超时' in j['error'], j)
    mod('2', 'net', noat=0, empty=1); c, j = do('scan', {'id': '4G2'}); ok('周围没有网络', c == 'failed' and j['error'] == '未搜索到可用网络', j); mod('2', 'net', deaf=0, empty=0)
    mod('2', nosim=1); c, j = do('scan', {'id': '4G2'}); ok('没有插卡', c == 'failed' and j['error'] == '卡 3 未安装 SIM 卡', j); mod('2', nosim=0)
    ok('卡名不对', http(LP, '/dev/scan', {'id': '4G9'})[0] == 404)
    c, j = do('scan', {}); ok('不写卡名仍是卡 1', c == 'done' and j['line'] == '5G' and dev()['select']['list'] == sel(0)['list'] != [], j)
    # —— APN
    a = apn('4G1'); ok('厂家的那条进了列表，名称是 APN 本身', a['on'] == '' and [(x['id'], x['name'], x['apn']) for x in a['list']] == [('a1', 'cmnet', 'cmnet')] and a['now'] == 'cmnet', a)
    ok('卡 1 不走这里', http(LP, '/dev/apn?card=5G')[0] == 404 and http(LP, '/dev/apn/use', {'card': '5G', 'id': ''})[0] == 400)
    for b, w in (({'apn': ''}, '空'), ({'apn': 'a b'}, 'APN'), ({'apn': 'x', 'user': 'a($)b'}, '用户名'), ({'apn': 'x' * 65}, 'APN'), ({'apn': 5}, 'APN')): c, r = http(LP, '/dev/apn/save', {'card': '4G1', **b}); ok(f'不接受 {str(b)[:40]}', c == 400 and w in r['error'], r)
    c, _ = http(LP, '/dev/apn/save', {'card': '4G1', 'apn': 'cmiot', 'name': '物联网'}); a = apn('4G1'); ok('卡 2 添加 APN', c == 200 and a['list'][1] == {'id': 'a2', 'name': '物联网', 'apn': 'cmiot', 'user': '', 'has_pass': False, 'auth': 0} and a['on'] == '', a)
    c, j = do('apn/use', {'card': '4G1', 'id': 'a2'}); a = apn('4G1'); ok('卡 2 启用', c == 'done' and a['on'] == 'a2' and a['now'] == 'cmiot' and sim()['vapn']['201'] == {'mode': 1, 'on': 'm1', 'list': [{'profileId': 'm1', 'profilename': '物联网', 'wanapn': 'cmiot'}]}, (j, a, sim()['vapn']))
    ok('卡 3 不受影响', apn('4G2')['on'] == '' and sim()['vapn']['101']['mode'] == 0)
    ok('使用中的不能删', http(LP, '/dev/apn/delete', {'card': '4G1', 'id': 'a2'})[0] == 409)
    http(LP, '/dev/apn/save', {'card': '4G1', 'apn': 'wrong'}); c, j = do('apn/use', {'card': '4G1', 'id': 'a3'}); a = apn('4G1'); ok('不能联网的 APN 会退回原来的', c == 'failed' and '已恢复原 APN' in j['error'] and a['on'] == 'a2' and a['now'] == 'cmiot' and sim()['links']['zte_mwan4'], (j, a))
    http(LP, '/dev/apn/save', {'card': '4G1', 'apn': 'corp.iot', 'user': 'joe', 'pass': 'S3cret/+&', 'auth': 2}); c, j = do('apn/use', {'card': '4G1', 'id': 'a4'}); a = apn('4G1'); m = sim()['mods']['1']; ok('带用户名密码的写进模块', c == 'done' and a['on'] == 'a4' and m['apn']['user'] == 'joe' and '($)chap($)joe($)S3cret/+&($)IPv4v6' in m['apn']['conf']['0'], (j, m['apn']))
    ok('密码不外传', 'S3cret' not in json.dumps([a, http(LP, '/dev/modem?card=4G1')[1], dev()]) and a['list'][3]['has_pass'] is True)
    ok('文件只有本机能读', stat.S_IMODE(os.stat(next(os.path.join(r, 'apn.json') for r, _, f in os.walk(d) if 'apn.json' in f)).st_mode) == 0o600)
    n = len(sim()['mods']['1']['orders']); c, j = do('apn/save', {'card': '4G1', 'id': 'a4', 'name': '公司专网'}); ok('只改名称不断网', apn('4G1')['list'][3]['name'] == '公司专网' and not [x for x in sim()['mods']['1']['orders'][n:] if isinstance(x, dict)] and apn('4G1')['list'][3]['has_pass'], j)
    c, j = do('apn/save', {'card': '4G1', 'id': 'a4', 'user': 'bob'}); a = apn('4G1'); ok('改坏使用中的，内容也退回', c == 'failed' and a['on'] == 'a4' and a['list'][3]['user'] == 'joe' and a['list'][3]['name'] == '公司专网' and sim()['mods']['1']['apn']['user'] == 'joe', (j, a))
    c, _ = http(LP, '/dev/apn/delete', {'card': '4G1', 'id': 'a3'}); ok('删除', c == 200 and [x['id'] for x in apn('4G1')['list']] == ['a1', 'a2', 'a4'])
    c, j = do('apn/use', {'card': '4G1', 'id': ''}); ok('换回自动', c == 'done' and apn('4G1')['on'] == '' and sim()['mods']['1']['apn']['mode'] == 'auto' and sim()['vapn']['201']['mode'] == 0, j)
    do('apn/use', {'card': '4G1', 'id': 'a2'}); http(DP, '/control', {'action': 'apn.set_mode', 'params': {'slot_id': 201, 'mode': 0}}); ok('旧 App 改回自动也认', apn('4G1')['on'] == '')
    mod('2', vpush=False); http(LP, '/dev/apn/save', {'card': '4G2', 'apn': 'cmiot'}); c, j = do('apn/use', {'card': '4G2', 'id': 'a2'}); ok('厂家那边改了模块没跟上时，直接写模块', c == 'done' and sim()['mods']['2']['apn']['apn'] == 'cmiot', (j, sim()['mods']['2']['apn']))
    mod('2', 'net', deaf=1); http(LP, '/dev/apn/save', {'card': '4G2', 'apn': 'corp.iot', 'user': 'joe', 'pass': 'x'}); c, j = do('apn/use', {'card': '4G2', 'id': 'a3'}); a = apn('4G2'); ok('模块不接受时不变', c == 'failed' and '未作更改' in j['error'] and a['on'] == 'a2', (j, a)); mod('2', 'net', deaf=0)
    mod('2', down=True); a = apn('4G2'); ok('模块不答时列表照样在', a['answers'] is False and len(a['list']) == 3, a); mod('2', down=False)
    # —— 重新启动后厂家把 APN 冲掉
    p.terminate(); p.wait(); mod('2', 'apn', mode='auto', apn='', user=''); p = start(); ok('重新启动后被改掉会再设一次', until(lambda: sim()['mods']['2']['apn']['apn'] == 'cmiot' and dev()['job']['state'] != 'running', 30) and apn('4G2')['on'] == 'a2', sim()['mods']['2']['apn'])
    r = http(LP, '/dev/modem/4G2')[1]; ok('诊断信息', r['web']['wan_apn'] == 'cmiot' and 'AT+COPS?' in r['at'] and r['trace'], r)
    t = http(LP, '/dev/log')[1]; ok('记录写明是哪张卡', any('卡 2 手动注册到 CHN-UNICOM' in x['text'] for x in t['log']) and any('卡 2 已切换 APN' in x['text'] for x in t['log']), t['log'][:12])
finally:
    p.kill(); s.kill(); e = open(d + '/err').read(); ok('程序没有报错', 'ERROR' not in e and 'runtime error' not in e, e[-1500:]); shutil.rmtree(d, ignore_errors=True)
print('全部通过' if not bad else f'{bad} 项失败'); sys.exit(bad > 0)
