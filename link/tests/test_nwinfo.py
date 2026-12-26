#!/usr/bin/env python3
"""原厂网络服务停了（卡 1 仍在线）：最多重新启动三次，信号改从基带读，不动卡 1。约一分钟。   test_nwinfo.py LINKD"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.parse, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29486, 29487; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:1200], flush=True)
def http(port, path, body=None):
    with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', None if body is None else json.dumps(body).encode()), timeout=60) as f: return f.status, json.load(f)
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
card = lambda **k: http(DP, '/test/' + urllib.parse.quote(json.dumps(k)))[1]
log = lambda: [x['text'] for x in http(LP, '/dev/log')[1]['log']]
st = lambda: {**http(LP, '/dev')[1], 'nets': [c['net'] for c in http(LP, '/dev/nets')[1]['cards']]}
job = lambda: st().get('job') or {}
def until(f, s=12):
    e = time.time() + s
    while time.time() < e:
        try:
            if f(): return True
        except OSError: pass
        time.sleep(.1)
    return False
d = tempfile.mkdtemp(); s = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
env = dict(os.environ, LINK_QMI_DIR=d, LINK_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', LINK_QUICK='1', LINK_HOME=d)
until(lambda: http(DP, '/state')); p = None
power = lambda: [x for x in card()['power'] if x.startswith('radio')]
try:
    dev(roam='International'); p = subprocess.Popen([BIN, str(LP)], stderr=open(d + '/err', 'a'), env=env); until(lambda: http(LP, '/version'))
    ok('服务在：不给替代读数', until(lambda: st()['nw'] == 1) and st()['nets'] == [None, None, None], st())
    dev(nwgone=True, nwheals=2, limited=1, online1=True)          # the state still says something, and something bad: it is old
    ok('发现服务停了，信号改从基带读', until(lambda: st()['nw'] == 0) and until(lambda: (st()['nets'][0] or {}).get('nr_rsrp') == -89), st())
    g = st()['nets'][0]; ok('4G、5G、频段和干扰都对', (g['lte_rsrp'], g['nr_band'], g['band'], g['nr_snr'], g['nr_rsrq']) == (-98, 'n78', 'LTE BAND 3', '0.5', -12), g)
    ok('小组件也用新读数', until(lambda: http(LP, '/widget')[1]['cards'][0]['rsrp'] == -89), http(LP, '/widget'))
    dev(sig=[-32768, -32768]); ok('基带也没有读数：如实为 0', until(lambda: (st()['nets'][0] or {}).get('nr_rsrp') == 0), st()['nets']); dev(sig=[-89, -98])
    ok('隔一段时间再试，第二次成功', until(lambda: st()['nw'] == 1, 60) and dev()['nwstarts'] == 2, (dev()['nwstarts'], log()))
    dev(msim='0'); ok('原厂不再查两个 4G 模块：卡 2、卡 3 由我们读', until(lambda: (st()['nets'][1] or {}).get('lte_rsrp') == -87 and st()['nets'][2]['lte_rsrp'] == -98) and st()['nets'][0] is None, st()['nets'])
    a, b = st()['nets'][1:]; ok('制式、运营商、漫游、频段都对', (a['type'], a['operator'], a['roaming'], a['band'], a['lte_pci'], a['lte_snr'], b['operator'], b['band'], b['plmn']) == ('LTE', 'China Unicom', 'International', 'LTE BAND 39', 101, '12.0', 'China Mobile Communication Corp.', 'LTE BAND 3', '46000'), (a, b))
    ok('统计也用这些读数', until(lambda: [c['rsrp'] for c in http(LP, '/widget')[1]['cards'][1:]] == [-87, -98]), http(LP, '/widget'))
    dev(nowinfo=1); time.sleep(1); ok('串口不答时改用模块的网页接口', until(lambda: (st()['nets'][1] or {}).get('lte_rsrp') == -90 and st()['nets'][1]['plmn'] == '46000'), st()['nets']); dev(nowinfo=0)
    ok('写进记录', any('已停止' in t for t in log()) and any('第 2 次' in t for t in log()), log())
    ok('恢复后写明', until(lambda: any('已恢复' in t for t in log())), log())
    ok('期间没有重新启动卡 1 射频', power() == [], power())
    dev(limited=0, nwgone=True, nwheals=99, nwstarts=0, scan_end='manual_selected'); http(LP, '/dev/scan', {'id': '5G'})
    ok('搜网时服务启动不了：直说，不搜', until(lambda: (st().get('job') or st()).get('state') != 'running' and '系统网络服务' in json.dumps(st(), ensure_ascii=False), 40), st())
    dev(nwheals=0); time.sleep(.3); http(LP, '/dev/scan', {'id': '5G'})
    ok('能启动时先启动再搜', until(lambda: len(st()['selects'][0]['list']) > 0, 40), st()['selects'])
    ok('全程没有重新启动卡 1 射频', power() == [], power())
    ok('不调用设备没有的接口', not dev()['wrong'], dev()['wrong'])
finally:
    if p: p.terminate()
    s.terminate()
    e = open(d + '/err').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-900:]); shutil.rmtree(d, ignore_errors=True)
print(f'{bad} 处失败'); sys.exit(bad > 0)
