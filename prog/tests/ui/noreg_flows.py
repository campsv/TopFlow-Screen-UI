"""Card 1 has a signal but no network lets it in, or roams with 数据漫游 off: say so, and never "3G" for a word we don't know.   noreg_flows.py RUNDIR SIM"""
import copy, json, sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim, ROOT
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
S0 = json.load(open(ROOT + '/tests/ui/sample_state_mu5252.json'))
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
html = lambda: (s.html('page'), open(run + '/out/page.html').read())[1]
def net(kind, roaming='Roaming', allowed=1, up=False):
    m = copy.deepcopy(S0['modems']); w = 'ipv4_connected' if up else 'ipv4_disconnected'
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': -74, 'lte_pci': 1, 'roaming': roaming}
    m[0]['sim']['imsi'] = '208150000000001'; m[0]['wwan'] = dict(m[0].get('wwan', {}), status=w)
    n = dict(S0['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=-74, roaming=roaming, roaming_allowed=allowed, wan_status=w)
    s.test({'state': {'modems': m, 'net': n}}); time.sleep(1.8); s.wait(lambda: not s.state()['island'], 9); return html()
try:
    s.unlock(); s.wait(lambda: s.link('/dev').get('lines'), 8); time.sleep(.5)
    h = net('LIMITED_SERVICE'); s.shot('limited')
    ok('有信号未注册：写未注册', '>未注册<' in h and '卡 1 有信号，但未能注册到网络' in h, h[:3500])
    h = net('LTE', allowed=0); s.shot('roamoff'); ok('漫游关闭写在提示里', '卡 1 未联网，数据漫游已关闭' in h, h[:3500])
    for k, want in (('LTE', 'gen-g4'), ('SOMETHING_NEW', 'gen-g4'), ('WCDMA', 'gen-g3'), ('SA', 'gen-g5')):
        h = net(k); ok(f'{k} 是 {want}', want in h, h[:300]); s.shot('gen-' + k)
finally: s.close() if hasattr(s, 'close') else s.p.kill()
print('失败', bad); sys.exit(bad > 0)
