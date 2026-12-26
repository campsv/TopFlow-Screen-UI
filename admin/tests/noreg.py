"""卡 1 有信号但未注册、漫游时关着数据漫游：直接写明；不认识的制式不写成 3G。noreg.py 电脑版linkd [截图目录]"""
import copy, json, os, sys, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import R, D, C, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
S = json.load(open(R + '/prog/tests/ui/sample_state_mu5252.json'))
def check(name, ok, more=''):
    global bad; bad += not ok; print('通过' if ok else '失败', name, '' if ok else more, flush=True)
def net(kind, allowed=1):
    m = copy.deepcopy(S['modems']); w = 'ipv4_disconnected'
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': -74, 'lte_pci': 1, 'roaming': 'Roaming'}
    m[0]['sim']['imsi'] = '208150000000001'; m[0]['wwan'] = dict(m[0].get('wwan', {}), status=w)
    st = {'state': {'modems': m, 'net': dict(S['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=-74, roaming='Roaming', roaming_allowed=allowed, wan_status=w)}}
    urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{D}/test/' + urllib.parse.quote(json.dumps(st))).read()
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    net('LIMITED_SERVICE')
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 860}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','dark')"); g.goto(f'http://127.0.0.1:{port}/admin/'); g.wait_for_timeout(1800)
    t = g.inner_text('body'); check('首页写未注册', '未注册' in t and '有信号，但未能注册到网络' in t, t[:900])
    if OUT: os.makedirs(OUT, exist_ok=True); g.screenshot(path=OUT + '/noreg.jpg', type='jpeg')
    g.click('[data-a="go:sim/mobile"]'); g.wait_for_timeout(900); check('点进去是蜂窝数据选项', '数据漫游' in g.inner_text('main') and '搜索网络' in g.inner_text('main'), g.inner_text('main')[:500])
    q = lambda path: json.load(urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{C}/dev/' + urllib.parse.quote(json.dumps(path))))
    l = q({})['links']; l['zte_mwan2'] = False; q({'links': l})
    net('LTE', 0); g.evaluate("location.hash='#/home'"); g.reload(); g.wait_for_timeout(1800); t = g.inner_text('body'); check('漫游关闭写在提示里', '卡 1 未联网，数据漫游已关闭' in t, t[:900])
    r = g.evaluate("['LIMITED_SERVICE','LTE','NEW_WORD','WCDMA','HSPA','SA','EDGE','NO_SERVICE'].map(t => GEN({ type: t, band: 'LTE BAND 39', lte_rsrp: -74 }))"); check('制式', r == ['未注册', '4G', '4G', '3G', '3G', '5G', '2G', '无服务'], r)
    check('没有报错', not er, er[:3]); b.close()
print('失败', bad); sys.exit(bool(bad))
