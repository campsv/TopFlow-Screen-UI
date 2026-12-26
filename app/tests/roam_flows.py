"""漫游：图标是卡自己的运营商，不是正在使用的网络。   roam_flows.py RUNDIR WWW LINKD"""
import copy, json, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd); S0 = p.test({})['state']
def cards(*c):
    m = copy.deepcopy(S0['modems'])
    for x, (imsi, op, plmn) in zip(m, c): x['net'].update(operator=op, plmn=plmn, roaming='Roaming' if imsi and imsi[:3] != plmn[:3] else 'Home'); x['sim']['imsi'] = imsi
    q = c[0][2]; p.test({'state': {'modems': m, 'net': dict(S0['net'], operator=c[0][1], mcc=int(q[:3]), mnc=int(q[3:]), roaming=m[0]['net']['roaming'])}}); p.page.wait_for_timeout(1500)
imgs = lambda: p.page.evaluate("[...document.querySelectorAll('img.opl')].map(i => Object.keys(LOGOS).find(k => i.src.endsWith(LOGOS[k])).replace(/-d$/, ''))")
try:
    p.login(); cards(('302220000000001', 'China Unicom', '46001'), ('454030000000001', 'CMCC', '46000'), ('440100000000001', 'CHN-UNICOM', '46001'))
    for n, open_ in (('home', 'home'), ('net', 'net'), ('sim', 'sim')):
        p.page.evaluate("n => open(n)", open_); p.page.wait_for_timeout(700); p.shot('roam-' + n); l, t = imgs(), p.text()
        ok(f'{n} 是卡自己的图标', 'telus' in l and 'three' in l and not any('china' in x for x in l[:2]) and 'NTT docomo' in t, (l, t[:500]))
        if n == 'net': ok('写出漫游网络', '漫游网络' in t and '中国移动' in t, t[:900])
    p.page.evaluate("open('mobile')"); p.page.wait_for_timeout(700); ok('数据漫游写出网络', '正在漫游（中国联通）' in p.text(), p.text()[:400])
    p.page.evaluate("DO.go('find')"); p.page.wait_for_timeout(700); ok('信号页', imgs() == ['three'] and 'NTT docomo' in p.text(), (imgs(), p.text()[:300]))
    cards(('460010000000001', 'T-Mobile', '310260'), ('460110000000001', 'CHN-CT', '46011'), ('999990000000001', 'CMCC', '46000')); p.page.evaluate("open('net')"); p.page.wait_for_timeout(700)
    ok('境内的卡在境外', imgs() == ['china-unicom', 'china-telecom'] and '未知运营商' in p.text(), (imgs(), p.text()[:400]))
    cards(('460010000000001', 'China Unicom', '46001'), ('', 'CMCC', '46000'), ('', 'CHN-CT', '46011'))
    ok('读不到 IMSI 时按网络；不漫游时没有漫游网络', imgs() == ['china-unicom', 'china-mobile', 'china-telecom'] and '漫游网络' not in p.text(), (imgs(), p.text()[:400]))
    cards(('302220000000001', 'China Unicom', '46001'), ('460010000000001', 'CMCC', '46000'), ('460110000000001', 'T-Mobile', '310260'))
    l = p.page.evaluate('[0,1,2].map(i => opIdx(i))'); p.page.evaluate("X.smsw = 0; DO.go('query')"); p.page.wait_for_timeout(700); t = p.text(); p.shot('roam-query')
    ok('查询指令按卡自己的运营商，境外卡没有', l == [-1, 1, 2] and not any(x in t for x in ('10086', '10010', '10001')), (l, t[:400]))
finally: p.close()
print('失败', bad); sys.exit(bad > 0)
