"""原厂网络服务停了，卡 1 仍在线，也不再查 4G 模块：显示自己读到的信号，不写无服务。   signal_flows.py RUNDIR WWW LINKD"""
import copy, json, sys, time; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:900], flush=True)
p = Phone(run, www, linkd); S0 = p.test({})['state']
def stale(kind='NO_SERVICE'):      # as on the device on 12-24: online, but the state holds nothing or old values
    m = copy.deepcopy(S0['modems'])
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': 0, 'nr_rsrp': 0, 'roaming': 'International'}; m[0]['wwan'] = dict(m[0].get('wwan', {}), status='ipv4_connected')
    for x in m[1:]: x['net'] = {'operator': '', 'type': '', 'band': '', 'lte_rsrp': 0, 'bars': 0}; x['wwan'] = dict(x.get('wwan', {}), status='ipv4_connected')
    return {'state': {'modems': m, 'net': dict(S0['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=0, bars=5, roaming='International', roaming_allowed=1, wan_status='ipv4_ipv6_connected')}}
try:
    p.login(); p.dev(nwgone=True, nwheals=99, msim='0'); p.test(stale())
    for _ in range(60):
        if p.page.evaluate("S?.reach?.[0] === 1 && S.modems[0].net.nr_rsrp === -89 && S.modems[2].net.lte_rsrp === -98"): break
        p.page.wait_for_timeout(1500)
    p.page.evaluate("open('home')"); p.page.wait_for_timeout(600); t = p.text(); p.shot('signal-home')
    ok('首页三张卡都是新读数', all(x in t for x in ('89', '87', '98')) and '无服务' not in t, t)
    p.page.evaluate("open('net')"); p.page.wait_for_timeout(600); t = p.text(); p.shot('signal-net'); ok('SIM 卡页没有无服务', '无服务' not in t and '87' in t, t)
    p.dev(sig=[-32768, -32768]); p.page.wait_for_timeout(9000); p.page.evaluate("open('home')"); p.page.wait_for_timeout(600); t = p.text(); p.shot('signal-none')
    ok('能上网但读不到：写明不影响上网，不写无服务', '无服务' not in t and '卡 1 信号读取失败，不影响上网' in t, t)
finally: p.close()
print('失败', bad); sys.exit(bad > 0)
