"""The marks show the card's own carrier, not the network it roams on.   roam_flows.py RUNDIR SIM"""
import copy, json, sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim, ROOT
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
S0 = json.load(open(ROOT + '/tests/ui/sample_state_mu5252.json'))
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
html = lambda: (s.html('page'), open(run + '/out/page.html').read())[1]
def cards(*c):      # (IMSI, network, its code), ... for cards 1 to 3
    m = copy.deepcopy(S0['modems'])
    for x, (imsi, op, plmn) in zip(m, c): x['net'].update(operator=op, plmn=plmn, roaming='Roaming' if imsi and imsi[:3] != plmn[:3] else 'Home'); x['sim']['imsi'] = imsi
    p = c[0][2]; s.test({'state': {'modems': m, 'net': dict(S0['net'], operator=c[0][1], mcc=int(p[:3]), mnc=int(p[3:]), roaming=m[0]['net']['roaming'])}}); time.sleep(1.5)
def marks(*want, no=(), text=()):
    h = html(); return all(f'url(op-{w})' in h or f'url(op-{w}-d)' in h for w in want) and not any(f'url(op-{n})' in h or f'url(op-{n}-d)' in h for n in no) and all(t in h for t in text)
try:
    s.unlock(); s.wait(lambda: s.link('/dev').get('lines'), 8); time.sleep(.5)
    # abroad cards here: TELUS on China Unicom, CMHK on China Mobile (same mark), docomo (no mark) on China Unicom
    cards(('302220000000001', 'China Unicom', '46001'), ('454030000000001', 'CMCC', '46000'), ('440100000000001', 'CHN-UNICOM', '46001'))
    time.sleep(5); s.wait(lambda: not s.state()['island'], 9); time.sleep(.6); s.shot('home'); s.html('page'); ok('首页不提醒漫游', '正在漫游' not in open(run + '/out/page.html').read())
    ok('首页', marks('three', no=('china-unicom', 'china-mobile'), text=('NTT docomo',)), html()[:3000])
    for way, p in (('settings.html', 'sim.html'), ('signal.html', 'find.html'), ('settings.html', 'mobile.html')):
        go('sub:' + way, 'sub:' + p); time.sleep(1); s.shot(p[:-5]); h = html()
        if p == 'mobile.html': ok('蜂窝数据选项写出正在使用的网络', '正在漫游（中国联通）' in h, h[:1500])
        else: ok(p, 'op-three' in h and 'NTT docomo' in h and not any(f'op-china-{n}' in h for n in ('unicom', 'mobile')), h[:1500])
        go('back', 'back')
    # a mainland card abroad, one at home, and one whose IMSI is not in the lists
    cards(('460010000000001', 'T-Mobile', '310260'), ('460110000000001', 'CHN-CT', '46011'), ('999990000000001', 'CMCC', '46000'))
    go('sub:settings.html', 'sub:sim.html'); time.sleep(1); s.shot('sim2'); ok('境内的卡在境外', marks('china-unicom', 'china-telecom', no=('tmobile', 'china-mobile'), text=('未知运营商',)), html()[:2500])
    cards(('', 'China Unicom', '46001'), ('', 'CMCC', '46000'), ('', 'CHN-CT', '46011')); time.sleep(1)
    ok('读不到 IMSI 时按网络', marks('china-unicom', 'china-mobile', 'china-telecom'), html()[:2500])
    # 查询流量与话费: by the card, and nothing of another carrier
    go('back', 'back'); cards(('302220000000001', 'China Unicom', '46001'), ('460010000000001', 'CMCC', '46000'), ('460110000000001', 'T-Mobile', '310260')); s.wait(lambda: not s.state()['island'], 9)
    go('sub:sms.html', 'sub:ask.html'); time.sleep(.6); h = html(); s.shot('ask'); ok('境外卡没有别家的指令', not any(t in h for t in ('10086', '10010', '10001')) and '以运营商说明为准' in h, h[:2500])
    import re; seg = re.findall(r"act:(x:[a-z]+:[12])'", h)
    for a, want in zip(seg, ('10010', '10001')): go(a); time.sleep(.6); h = html(); ok(f'境内卡用自己的指令 {want}', want in h and '10086' not in h, h[:2500])
finally: s.close() if hasattr(s, 'close') else s.p.kill()
print('失败', bad); sys.exit(bad > 0)
