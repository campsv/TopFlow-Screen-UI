"""App 2.8: carrier marks instead of names, network kinds written one way.   app6_flows.py RUNDIR WWW LINKD"""
import json, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd)
def go(*a):
    for x in a: p.tap(x)
imgs = lambda: p.page.evaluate("[...document.querySelectorAll('img.opl')].map(i => [i.alt, i.naturalWidth])")
OLD = ('NSA', ' SA', 'LTE', '5GA')
js = lambda n: p.page.evaluate(f'GEN({json.dumps(n)})')
try:
    p.login(); p.page.wait_for_timeout(1200)
    i = imgs(); ok('首页三张卡都是图标', len(i) == 3 and all(w >= 72 for _, w in i), i); ok('首页不写名字和老制式', not any(t in p.text() for t in ('CMHK', 'csl') + OLD), p.text()[:400]); p.shot('home')
    n = p.page.evaluate("[...document.querySelectorAll('.hc')].map(x => x.dataset.a)"); ok('首页三张卡各一行，都能点进自己的流量', n == ['go:usage:5G', 'go:usage:4G1', 'go:usage:4G2'], n)
    import urllib.request; G = 1 << 30; urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{LP}/dev/plan', json.dumps({'id': '4G2', 'bytes': 20 * G, 'on': True}).encode()), timeout=9).read(); p.page.evaluate('load.dev().then(paint)'); ok('卡 3 的套餐只算卡 3', p.until(lambda: '/ 20 GB' in p.text() and p.text().count('未设置套餐') == 2), p.text()[:400])
    ok('制式统一', [js(x) for x in ({'type': 'ENDC', 'nr_bw': '80'}, {'type': 'SA', 'nr_bw': '100', 'nrca': '1,2,1,1,3,60,0,-80;'}, {'type': 'SA', 'nr_bw': '20', 'nrca': '1,2,1,1,3,20,0;2,3,1,1,4,20,0;'}, {'type': 'LTE'}, {'type': 'WCDMA'}, {'type': 'HSPA+'}, {'type': 'EDGE'}, {'type': 'NO_SERVICE'}, {})] == ['5G', '5G+', '5G+', '4G', '3G', '3G', '2G', '无服务', ''])
    ok('没有图标的写名字', p.page.evaluate("opTag({operator: '<b>Foo', plmn: '99999'})") == '&lt;b&gt;Foo' and p.page.evaluate("opLogo({mcc: 302, mnc: 720, operator: 'x'})") == 'rogers' and p.page.evaluate("opLogo({operator: 'CHN-UNICOM'})") == 'china-unicom')
    go('tab:net'); p.page.wait_for_timeout(700); ok('网络页是图标', len(imgs()) >= 3, imgs()); ok('网络页没有老写法', not any(t in p.text() for t in ('5G NSA', 'LTE', '5GA')), p.text()[:600]); p.shot('net')
    white = lambda: p.page.evaluate('''() => [...document.querySelectorAll('img.opl')].map(i => { const c = document.createElement('canvas'); c.width = c.height = 72; const x = c.getContext('2d'); x.drawImage(i, 0, 0); const d = [[2, 36], [36, 2], [4, 4], [68, 68]].map(q => [...x.getImageData(q[0], q[1], 1, 1).data]); return d.filter(v => v[3] > 200 && Math.min(v[0], v[1], v[2]) > 235).length; })''')
    ok('图标没有白底', white() and not any(white()), white())
    p.page.evaluate("S.modems[1].net.operator = 'Rogers', S.modems[1].net.plmn = '302720', S.modems[1].sim.imsi = '302720000000001'"); go('go:find'); p.page.wait_for_timeout(500); ok('找信号页是图标', len(imgs()) >= 2 and not any(t in p.text() for t in ('CMHK', 'csl')), [imgs(), p.text()[:300]]); p.shot('find')
    ok('eSIM 按名字找图标', p.page.evaluate("[opLogo({operator: 'Rogers'}), opLogo({operator: 'T-Mobile'}), opLogo({operator: 'Airalo'}), opLogo({operator: ''})]") == ['rogers', 'tmobile', '', ''], p.page.evaluate("[opLogo({operator: 'Rogers'}), opLogo({operator: 'T-Mobile'}), opLogo({operator: 'Airalo'}), opLogo({operator: ''})]"))
    ok('深底浅底各用一份', p.page.evaluate("opImg('china-telecom', '', true) !== opImg('china-telecom', '', false)"))
    # long marks get the width they need, on every page that shows them
    LONG = '''async q => { S.net.mcc = 302; S.net.mnc = 220; S.net.operator = 'TELUS'; const m = S.modems, o = [['TELUS', '302220'], ['LG U+', '45006'], ['csl', '45400']]; o.forEach(([a, b], i) => { m[i].net.operator = a; m[i].net.plmn = b; m[i].sim.imsi = b.padEnd(15, '0'); });
      X.dev = X.dev || {}; X.dev.select = { manual: 0, list: [{ name: 'TELUS', plmn: '302220', rat: 12, state: 2 }, { name: 'smartfren', plmn: '51009', rat: 7, state: 1 }, { name: 'CMCC', plmn: '46000', rat: 7, state: 1 }] }; X.dev.selects = [X.dev.select, { manual: 0, list: [] }, { manual: 0, list: [] }];
      X.esim = { card: 'euicc', writable: true, job: {}, profiles: [{ iccid: '8900000000000000001', name: '加拿大', provider: 'TELUS', enabled: 1 }, { iccid: '8900000000000000002', name: '香港', provider: 'csl', enabled: 0 }] }; paint();
      await Promise.all([...document.querySelectorAll('img.opl')].map(i => i.decode().catch(() => 0)));      /* the page may have been drawn again meanwhile */
      return [...document.querySelectorAll('img.opl')].filter(i => i.offsetWidth).map(i => { const r = i.getBoundingClientRect(), b = (i.closest('.li,.card,.mini,section,button') || document.body).getBoundingClientRect(); return [i.alt, i.naturalWidth / i.naturalHeight, r.width / r.height, r.width, r.height, r.right <= b.right + 1 && r.left >= b.left - 1, getComputedStyle(i).objectFit]; }); }'''
    for th in (0, 1):
        p.page.evaluate("t => { me.theme = t; paint(); }", th)
        for page, n in (('home', 2), ('net', 3), ('find', 2), ('sim', 3), ('nets', 3), ('esim1:8900000000000000001', 1)):
            p.page.evaluate("n => open(n)", page.split(':')[0]) if ':' not in page and page in ('home', 'net', 'sim') else p.page.evaluate("d => DO.go ? DO.go(...d.split(':')) : null", page)
            p.page.wait_for_timeout(350); l = p.page.evaluate(LONG, ''); p.shot(f"long-{page.split(':')[0]}-{th}")
            t = [x for x in l if x[1] > 1.6]; ok(f'长条图标放宽 {page.split(":")[0]} {"浅" if th else "深"}', len(l) >= n and t and all(x[5] and (abs(x[1] - x[2]) < .08 or x[6] == 'contain') and x[3] >= 40 for x in t), l)
finally: p.close()
print('失败', bad); sys.exit(bad > 0)
