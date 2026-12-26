"""卡 1 有信号但未注册、漫游时关着数据漫游：直接写明；不认识的制式不写成 3G。   noreg_flows.py RUNDIR WWW LINKD"""
import copy, json, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd); S0 = p.test({})['state']
def net(kind, allowed=1):
    m = copy.deepcopy(S0['modems']); w = 'ipv4_disconnected'
    m[0]['net'] = {'operator': 'CMCC', 'plmn': '46000', 'type': 'LTE', 'band': 'LTE BAND 39', 'lte_rsrp': -74, 'lte_pci': 1, 'roaming': 'Roaming'}
    m[0]['sim']['imsi'] = '208150000000001'; m[0]['wwan'] = dict(m[0].get('wwan', {}), status=w)
    p.test({'state': {'modems': m, 'net': dict(S0['net'], operator='CMCC', mcc=460, mnc=0, type=kind, band='LTE BAND 39', nr_band='', nr_rsrp=0, nrca='', lte_rsrp=-74, roaming='Roaming', roaming_allowed=allowed, wan_status=w)}}); p.page.wait_for_timeout(2500)
gen = lambda t: p.page.evaluate("t => GEN({ type: t, band: 'LTE BAND 39', lte_rsrp: -74 })", t)
try:
    p.login(); net('LIMITED_SERVICE'); p.page.evaluate("open('home')"); p.page.wait_for_timeout(500); t = p.text(); p.shot('noreg-home')
    ok('首页写未注册', '未注册' in t and '有信号，但未能注册到网络' in t, t)
    p.page.evaluate("open('net')"); p.page.wait_for_timeout(500); ok('各卡状态写未注册', '未注册' in p.text(), p.text())
    net('LTE', 0); p.page.evaluate("open('home')"); p.page.wait_for_timeout(500); t = p.text(); ok('漫游关闭写在提示里', '数据漫游已关闭' in t, t)
    ok('制式', [gen(x) for x in ('LIMITED_SERVICE', 'LTE', 'NEW_WORD', 'WCDMA', 'HSPA', 'SA', 'EDGE', 'NO_SERVICE')] == ['未注册', '4G', '4G', '3G', '3G', '5G', '2G', '无服务'])
finally: p.close()
print('失败', bad); sys.exit(bad > 0)
