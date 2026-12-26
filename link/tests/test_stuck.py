#!/usr/bin/env python3
"""卡 1 有信号但注册不上：自动重新启动射频，最多三次。约一分半钟。   test_stuck.py LINKD"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29494, 29495; bad = 0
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
d = tempfile.mkdtemp(); s = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
env = dict(os.environ, LINK_QMI_DIR=d, LINK_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', LINK_QUICK='1', LINK_HOME=d)
until(lambda: http(DP, '/state')); p = None
tries = lambda: len([t for t in log() if '正在重新启动射频' in t])
try:
    dev(stuck=2); p = subprocess.Popen([BIN, str(LP)], stderr=open(d + '/err', 'a'), env=env); until(lambda: http(LP, '/version')); time.sleep(4)
    ok('不会马上动手，先等基带自己注册', tries() == 0, log())
    ok('重新启动射频两次后注册上', until(lambda: not dev()['stuck'], 45) and tries() == 2, log())
    ok('失败的那次写明仍未注册，不因为别的卡在线就算成功', any('仍未注册到网络' in t for t in log()), log())
    time.sleep(3); dev(stuck=99); ok('之后再遇到，重新从三次算起', until(lambda: tries() == 5, 75), log())
    a = dev()['stuck']; time.sleep(4); ok('三次后停手', tries() == 5 and dev()['stuck'] == a == 96, (tries(), a))
    ok('不调用设备没有的接口', not dev()['wrong'], dev()['wrong'])
finally:
    if p: p.terminate()
    s.terminate()
    e = open(d + '/err').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-900:]); shutil.rmtree(d, ignore_errors=True)
print(f'{bad} 处失败'); sys.exit(bad > 0)
