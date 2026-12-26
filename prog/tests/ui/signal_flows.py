"""The vendor's network service is gone while card 1 is online, and leaves the 4G modules alone: our own readings are shown, and never 无服务.   signal_flows.py RUNDIR SIM"""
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
def stale(kind='NO_SERVICE'):      # as on the device on 12-24: online, but the state holds nothing or old values
    m = copy.deepcopy(S0['modems'])
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': 0, 'nr_rsrp': 0, 'roaming': 'International'}; m[0]['wwan'] = dict(m[0].get('wwan', {}), status='ipv4_connected')
    for x in m[1:]: x['net'] = {'operator': '', 'type': '', 'band': '', 'lte_rsrp': 0, 'bars': 0}; x['wwan'] = dict(x.get('wwan', {}), status='ipv4_connected')
    return {'state': {'modems': m, 'net': dict(S0['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=0, bars=5, roaming='International', roaming_allowed=1, wan_status='ipv4_ipv6_connected')}}
try:
    s.unlock(); s.wait(lambda: s.link('/dev').get('lines'), 8); time.sleep(.5)
    s.dev(nwgone=True, nwheals=99, msim='0'); s.test(stale())
    s.wait(lambda: s.link('/dev/nets')['cards'][0]['reach'] == 1 and s.link('/dev/nets')['cards'][0]['net'], 90); print(s.link('/dev/nets')['cards'][0]); time.sleep(5)
    h = html(); s.shot('signal-home'); ok('首页三张卡都是新读数', all(x in h for x in ('−89', '−87', '−98', 'gen-g5')) and '无服务' not in h, h[:3500])
    s.dev(sig=[-32768, -32768]); time.sleep(8); h = html(); s.shot('signal-none')
    ok('能上网但读不到：写明不影响上网，不写无服务', '无服务' not in h and '卡 1 信号读取失败，不影响上网' in h, h[:3500])
finally: s.close() if hasattr(s, 'close') else s.p.kill()
print('失败', bad); sys.exit(bad > 0)
