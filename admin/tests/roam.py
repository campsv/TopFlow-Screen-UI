"""漫游：图标是卡自己的运营商，不是正在使用的网络。roam.py 电脑版linkd [截图目录]"""
import copy, json, os, sys, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import R, D, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
S = json.load(open(R + '/prog/tests/ui/sample_state_mu5252.json'))
def check(name, ok, more=''):
    global bad; bad += not ok; print('通过' if ok else '失败', name, '' if ok else more, flush=True)
def cards(*c):
    m = copy.deepcopy(S['modems'])
    for x, (imsi, op, plmn) in zip(m, c): x['net'].update(operator=op, plmn=plmn, roaming='Roaming' if imsi and imsi[:3] != plmn[:3] else 'Home'); x['sim']['imsi'] = imsi
    p = c[0][2]; st = {'state': {'modems': m, 'net': dict(S['net'], operator=c[0][1], mcc=int(p[:3]), mnc=int(p[3:]), roaming=m[0]['net']['roaming'])}}
    urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{D}/test/' + urllib.parse.quote(json.dumps(st))).read()
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    cards(('302220000000001', 'China Unicom', '46001'), ('454030000000001', 'CMCC', '46000'), ('440100000000001', 'CHN-UNICOM', '46001'))
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 860}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','dark')"); g.goto(f'http://127.0.0.1:{port}/admin/'); g.wait_for_timeout(1200)
    def go(n):
        g.evaluate("n=>{location.hash='#/'+n}", n); g.wait_for_function("()=>document.querySelector('h1')&&!/正在载入/.test(document.body.innerText)", timeout=12000); g.wait_for_timeout(700)
        if OUT: os.makedirs(OUT, exist_ok=True); g.screenshot(path=f'{OUT}/{n}.jpg', type='jpeg', full_page=True)
        return g.inner_text('main' if g.query_selector('main') else 'body'), [x.replace('-d', '') for x in g.evaluate("[...document.querySelectorAll('main img.opl')].map(i=>i.dataset.op)")]
    for n in ('home', 'sim', 'modem'):
        t, l = go(n); check(f'{n} 是卡自己的图标', l[:2] == ['telus', 'three'] and not any('china' in x for x in l) and 'NTT docomo' in t, (l, t[:400]))
        if n == 'modem': check('写出漫游网络', '漫游网络' in t and '中国联通' in t and '中国移动' in t, t[:600])
        if n == 'sim': g.evaluate("X.v.s_sim='mobile';paint()"); g.wait_for_timeout(300); t = g.inner_text('main'); check('数据漫游写出网络', '正在漫游（中国联通）' in t, t[:900]); g.evaluate("X.v.s_sim='';paint()")
    cards(('460010000000001', 'T-Mobile', '310260'), ('460110000000001', 'CHN-CT', '46011'), ('999990000000001', 'CMCC', '46000')); g.reload(); g.wait_for_timeout(1500); t, l = go('sim')
    check('境内的卡在境外', l == ['china-unicom', 'china-telecom'] and '未知运营商' in t, (l, t[:400]))
    cards(('460010000000001', 'China Unicom', '46001'), ('', 'CMCC', '46000'), ('', 'CHN-CT', '46011')); g.reload(); g.wait_for_timeout(1500); t, l = go('modem')
    check('读不到 IMSI 时按网络；不漫游时没有漫游网络', l == ['china-unicom', 'china-mobile', 'china-telecom'] and '漫游网络' not in t, (l, t[:400]))
    cards(('302220000000001', 'China Unicom', '46001'), ('460010000000001', 'CMCC', '46000'), ('460110000000001', 'T-Mobile', '310260')); g.reload(); g.wait_for_timeout(1500)
    l = g.evaluate('[0,1,2].map(smsOp)'); check('查询指令按卡自己的运营商，境外卡没有', l == [-1, 1, 2], l)
    check('没有报错', not er, er[:3]); b.close()
print('失败', bad); sys.exit(bool(bad))
