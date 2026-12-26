"""原厂网络服务停了，卡 1 仍在线，也不再查 4G 模块：显示自己读到的信号，不写无服务。stale.py 电脑版linkd [截图目录]"""
import copy, json, os, sys, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import R, D, C, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
S0 = json.load(open(R + '/prog/tests/ui/sample_state_mu5252.json'))
def check(name, ok, more=''):
    global bad; bad += not ok; print('通过' if ok else '失败', name, '' if ok else more, flush=True)
def stale(kind='NO_SERVICE'):      # as on the device on 12-24: online, but the state holds nothing or old values
    m = copy.deepcopy(S0['modems'])
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': 0, 'nr_rsrp': 0, 'roaming': 'International'}; m[0]['wwan'] = dict(m[0].get('wwan', {}), status='ipv4_connected')
    for x in m[1:]: x['net'] = {'operator': '', 'type': '', 'band': '', 'lte_rsrp': 0, 'bars': 0}; x['wwan'] = dict(x.get('wwan', {}), status='ipv4_connected')
    return {'state': {'modems': m, 'net': dict(S0['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=0, bars=5, roaming='International', roaming_allowed=1, wan_status='ipv4_ipv6_connected')}}
q = lambda port, kind, o: json.load(urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{port}/{kind}/' + urllib.parse.quote(json.dumps(o))))
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    q(C, 'dev', {'nwgone': True, 'nwheals': 99, 'msim': '0'}); q(D, 'test', stale())
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 860}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    shot = lambda n: OUT and (os.makedirs(OUT, exist_ok=True), g.screenshot(path=f'{OUT}/{n}.jpg', type='jpeg'))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','dark')"); g.goto(f'http://127.0.0.1:{port}/admin/')
    for _ in range(60):
        if g.evaluate("S?.reach?.[0] === 1 && S.modems[0].net.nr_rsrp === -89 && S.modems[2].net.lte_rsrp === -98"): break
        g.wait_for_timeout(1500)
    t = g.inner_text('body'); shot('signal-home'); check('首页三张卡都是新读数', all(x in t for x in ('89', '87', '98')) and '无服务' not in t, t[:1500])
    q(C, 'dev', {'sig': [-32768, -32768]}); g.wait_for_timeout(9000); t = g.inner_text('body'); shot('signal-none')
    check('能上网但读不到：写明不影响上网，不写无服务', '无服务' not in t and '卡 1 信号读取失败，不影响上网' in t, t[:1500])
    check('没有报错', not er, er[:3]); b.close()
print('失败', bad); sys.exit(bool(bad))
