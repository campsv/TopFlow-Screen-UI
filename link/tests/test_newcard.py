#!/usr/bin/env python3
"""卡 1 换了一张卡：上一张卡的手动选网、锁定频段和 APN 不留给它，数据漫游不动。   test_newcard.py LINKD"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29490, 29491; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:1200], flush=True)
def http(port, path, body=None):
    with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', None if body is None else json.dumps(body).encode()), timeout=60) as f: return f.status, json.load(f)
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
card = lambda **k: http(DP, '/test/' + urllib.parse.quote(json.dumps(k)))[1]
log = lambda: [x['text'] for x in http(LP, '/dev/log')[1]['log']]
def until(f, s=12):
    e = time.time() + s
    while time.time() < e:
        try:
            if f(): return True
        except OSError: pass
        time.sleep(.1)
    return False
def conf(): return dict(l.split('=', 1) for l in open(d + '/topflow.conf').read().split('\n') if '=' in l) if os.path.exists(d + '/topflow.conf') else {}
def apn(**k): v = dev()['vapn']; v['1'].update(k); return dev(vapn=v)['vapn']['1']
A, B = '8986011234567890123', '89331500000000000017'
d = tempfile.mkdtemp(); s = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
env = dict(os.environ, LINK_QMI_DIR=d, LINK_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', LINK_QUICK='1', LINK_HOME=d)
start = lambda: subprocess.Popen([BIN, str(LP)], stderr=open(d + '/err', 'a'), env=env)
until(lambda: http(DP, '/state')); p = None
try:
    apn(mode=1, on='m1'); dev(nsm='manual_select', roam='Roaming')
    p = start(); until(lambda: http(LP, '/version'))
    ok('第一次运行只记下这张卡和它的 APN', until(lambda: conf().get('card') and conf().get('apn1', '').endswith(',m1')), conf())
    time.sleep(3); k = dev()
    ok('同一张卡：手动选网和 APN 不动', k['nsm'] == 'manual_select' and k['vapn']['1']['mode'] == 1 and not any('更换' in t for t in log()), log())
    ok('保存的不是卡号', A not in open(d + '/topflow.conf').read() and oct(os.stat(d + '/topflow.conf').st_mode)[-1] in '04')
    first = conf()['card']; dev(calls=[]); card(modem=B)
    ok('换卡：恢复自动选网', until(lambda: dev()['nsm'] == 'auto_select'), dev()['nsm'])
    ok('换卡：恢复自动 APN', until(lambda: dev()['vapn']['1']['mode'] == 0))
    ok('记录里写明做了什么', until(lambda: any('卡 1 已更换 SIM 卡，恢复自动选网，恢复自动 APN' in t for t in log())), log())
    ok('记下新卡', until(lambda: conf().get('card') not in ('', None, first)), conf())
    ok('不动数据漫游', not any('roam' in json.dumps(c).lower() and 'set' in str(c[1]) for c in dev()['calls']), dev()['calls'])
    card(modem=A); ok('换回第一张卡：恢复它的 APN', until(lambda: dev()['vapn']['1']['mode'] == 1 and dev()['vapn']['1']['on'] == 'm1'), dev()['vapn'])
    until(lambda: conf().get('card') == first)
    apn(mode=0); ok('手动改回自动后不再记着', until(lambda: 'apn1' not in conf()), conf())
    n = len(log()); card(modem='')
    time.sleep(3); card(modem=A); time.sleep(3); ok('一时读不到卡号，不当成换卡', len([t for t in log() if '更换' in t]) == 2, log())
    p.terminate(); p.wait(); card(modem=B); p = start(); ok('关机时换的卡，开机后也认得', until(lambda: conf().get('card') != first, 20), conf())
    # 锁定的频段
    p.terminate(); p.wait(); t = dev()['tune']; t.update(bands='78'); dev(tune=t)
    open(d + '/topflow.conf', 'a').write('tune=sa,78,1,3,28,41,78,79\n'); card(modem=A); p = start()
    ok('换卡：信号优化锁定的频段恢复', until(lambda: dev()['tune']['bands'] == '1,3,28,41,78,79', 20), dev()['tune'])
    # 锁定的频段上有信号，但不让注册
    p.terminate(); p.wait(); t = dev()['tune']; t.update(bands='78'); dev(tune=t, limited=True)
    open(d + '/topflow.conf', 'a').write('tune=sa,78,1,3,28,41,78,79\n'); p = start()
    ok('锁定频段有信号但注册不上：也恢复全部频段', until(lambda: dev()['tune']['bands'] == '1,3,28,41,78,79', 20), dev()['tune']); dev(limited=False)
    # 新卡没有自动连上
    until(lambda: conf().get('card') == first); l = dev()['links']; l['zte_mwan2'] = False; dev(links=l); card(modem=B)
    ok('换卡后没有自动连上：重新拨号一次', until(lambda: any('重新拨号' in t for t in log()), 40) and dev()['links']['zte_mwan2'], log())
    # 搜网时基带每次都要几秒才回答
    until(lambda: http(LP, '/dev')[1]['job']['state'] != 'running', 30); dev(slow=3); a = time.time(); http(LP, '/dev/scan', {})
    ok('搜网按时间结束，不按次数', until(lambda: http(LP, '/dev')[1]['job']['state'] == 'failed', 45) and '搜索超时' in http(LP, '/dev')[1]['job']['error'], (time.time() - a, http(LP, '/dev')[1]['job'])); dev(slow=0)
    ok('不调用设备没有的接口', not dev()['wrong'], dev()['wrong'])
finally:
    if p: p.terminate()
    s.terminate()
    e = open(d + '/err').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-900:]); shutil.rmtree(d, ignore_errors=True)
print(f'{bad} 处失败'); sys.exit(bad > 0)
