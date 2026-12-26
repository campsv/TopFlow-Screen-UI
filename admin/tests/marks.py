"""运营商图标：每个写运营商的地方都是图标，长条的按比例放宽，深色换亮的那份，没有图标的才写名字。marks.py 电脑版linkd [截图目录]"""
import copy, json, os, sys, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import R, D, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
S = json.load(open(R + '/prog/tests/ui/sample_state_mu5252.json')); m = copy.deepcopy(S['modems'])
for i, (o, p) in enumerate((('TELUS', '302220'), ('China Unicom', '46001'), ('csl', '45400'))): m[i]['net'].update(operator=o, plmn=p); m[i]['sim']['imsi'] = (p + '0' * 15)[:15]
ST = {'state': {'net': dict(S['net'], mcc=302, mnc=220, operator='TELUS', type='SA', nr_bw='100', nrca='0,1,1,1,1,60,0,-80,-10,20,0;'), 'modems': m}}
NETS = [{'name': 'CHINA MOBILE', 'plmn': '46000', 'rat': 13, 'state': 1}, {'name': 'CHN-UNICOM', 'plmn': '46001', 'rat': 7, 'state': 2}, {'name': 'Rogers Wireless', 'plmn': '302720', 'rat': 12, 'state': 1}, {'name': 'Nowhere Tel', 'plmn': '99999', 'rat': 2, 'state': 3}]
SIMS = [{'iccid': '8985200000000000001', 'name': '香港', 'provider': 'csl', 'enabled': 1}, {'iccid': '8985200000000000002', 'name': '旅行', 'provider': 'Some MVNO', 'enabled': 0}]
def check(name, ok, more=''):
    global bad; bad += not ok; print('通过' if ok else '失败', name, '' if ok else more)
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{D}/test/' + urllib.parse.quote(json.dumps(ST))).read()
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server'])
    for tag, w, dark in (('浅色', 1360, 0), ('手机深色', 390, 1)):
        er = []; g = b.new_context(viewport={'width': w, 'height': 860}, locale='zh-CN').new_page()
        g.on('pageerror', lambda e: er.append(str(e))); g.on('console', lambda c: er.append(c.text) if c.type == 'error' else None)
        g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','%s')" % ('dark' if dark else 'light')); g.goto(f'http://127.0.0.1:{port}/admin/'); g.wait_for_timeout(1200)
        marks = lambda q='': g.evaluate("q=>[...document.querySelectorAll(q+' img.opl')].map(i=>({k:i.dataset.op,n:i.naturalWidth/i.naturalHeight,r:i.width/i.height,h:i.height,a:i.alt}))", q)
        def go(n, wait=700):
            g.evaluate("n=>{location.hash='#/'+n}", n); g.wait_for_function("()=>document.querySelector('h1')&&!/正在载入/.test(document.body.innerText)", timeout=12000); g.wait_for_timeout(wait)
            if OUT: os.makedirs(OUT, exist_ok=True); g.screenshot(path=f'{OUT}/{n}-{w}.jpg', type='jpeg', full_page=True)
            return g.inner_text('main' if g.query_selector('main') else 'body')
        want = ['telus-d', 'china-unicom-d', 'csl'] if dark else ['telus', 'china-unicom', 'csl']
        for n in ('home', 'sim', 'modem'):
            t = go(n); l = marks()
            check(f'{tag} {n} 三张卡都是图标', [x['k'] for x in l] == want, l)
            check(f'{tag} {n} 图标不变形，长条的放宽', all(abs(x['n'] - x['r']) < .06 for x in l) and l and l[0]['r'] > 2.4, l)
            check(f'{tag} {n} 不再写名字', not any(x in t for x in ('TELUS', 'China Unicom', 'CMCC', 'CTCC', '中国联通', 'csl')), t[:300])
        go('sim'); g.evaluate("s=>{X.v.s_sim='esim';X.esim={card:'euicc',profiles:s,writable:true,job:{}};paint()}", SIMS); g.wait_for_timeout(300); l = marks('table')
        check(f'{tag} eSIM 表里认得出的是图标，认不出的写名字', [x['k'] for x in l] == ['csl'] and 'Some MVNO' in g.inner_text('table'), l)
        if OUT: g.screenshot(path=f'{OUT}/esim-{w}.jpg', type='jpeg', full_page=True)
        g.evaluate("l=>{X.dev.selects=[{list:l,manual:1},{list:[],manual:0},{list:[],manual:0}];DO.netscan(0)}", NETS); g.wait_for_timeout(500); l = marks('.rads'); t = g.inner_text('.rads')
        check(f'{tag} 选网络 有图标的带图标', [x['k'].replace('-d', '') for x in l] == ['china-mobile', 'china-unicom', 'rogers'] and all(x['h'] == 24 for x in l), l)
        check(f'{tag} 选网络 制式只有 3G/4G/5G', 'NSA' not in t and 'Nowhere Tel' in t and '3G' in t, t)
        if OUT: g.screenshot(path=f'{OUT}/pick-{w}.jpg', type='jpeg')
        g.keyboard.press('Escape'); g.wait_for_timeout(300)
        t = go('myip', 1500); l = marks(); check(f'{tag} 我的 IP 认得出的运营商是图标', sorted(x['k'].replace('-d', '') for x in l) == ['china-mobile', 'china-mobile', 'tmobile'] and 'CMHK' not in t, (l, t[:200]))
        check(f'{tag} 没有报错', not er, er[:3])
    b.close()
print('失败', bad); sys.exit(bool(bad))
