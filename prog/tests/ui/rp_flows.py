"""分流 on the screen: the one page, where each kind goes, single devices, and 高级 (rules and groups).   rp_flows.py RUNDIR SIM
Without mihomo here: 按去向 says so and stays off, with the rules made; link/tests/rp_lab.py runs it for real."""
import sys, time, json, os
os.environ['LINK_BLOCK_ADS'] = os.environ['LINK_BLOCK_BAD'] = 'file:///nonexistent'
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:800], flush=True)
def go(*a):
    for x in a: s.act(x)
def has(sel, t=8): return s.wait(lambda: s.rect(sel), t)
def text(t, w=12):
    def f():
        s.cmd(f"html {run}/out/_now.html")
        try: return t in open(run + '/out/_now.html').read()
        except OSError: return False
    return s.wait(f, w)
sp = lambda: s.link('/split')
rp = lambda: s.link('/proxy/rp')
kind = lambda i: [k for k in sp()['kinds'] if k['id'] == i][0]
idle = lambda: s.wait(lambda: not sp()['job']['kind'], 15)
at = lambda p, t=5: s.wait(lambda: s.state()['page'] == p, t)
def act_of(page, part):
    a = s.link('/stats/screen?page=' + page)['acts']; return [i for i, x in enumerate(a) if part in x['path'] + x['body']][0]
def tap(page, part): time.sleep(.6); go(f'x:sa:{act_of(page, part)}')
A, B = '32:03:f1:e9:5c:ab', 'aa:bb:cc:00:11:22'
try:
    [open(run + f'/card/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    s.dev(clients=[{"mac": A, "name": "Secret", "ip": "192.168.0.101"}, {"mac": B, "name": "Guest-Phone", "ip": "192.168.0.50"}]); time.sleep(2)
    s.unlock(); go('sub:settings.html'); ok('设置里只有一个“分流”', has('a[href="act:sub:stsplit.html"]') and not s.rect('a[href="act:sub:strp.html"]') and text('不分流'))
    go('sub:stsplit.html'); ok('分流页：三种分法和个别设备', text('按目的地') and text('均衡') and text('选择设备') and text('均使用主卡')); time.sleep(.4); s.shot('split-none')

    tap('split', '"mode":"share"'); ok('选平摊', s.wait(lambda: sp()['mode'] == 'share' and s.link('/lan')['balance']['mode'] == 1, 8), sp()['mode']); ok('列出每张卡分多少', text('按连接') and text('按设备')); time.sleep(3); s.shot('split-share')
    tap('split', '"by":2'); ok('改成按设备', s.wait(lambda: s.link('/lan')['balance']['mode'] == 2, 8)); idle()
    tap('split', '"mode":"none"'); ok('改回不分', s.wait(lambda: sp()['mode'] == 'none', 8)); idle()

    tap('split', '"mode":"kind"'); ok('选按去向：这里没有 mihomo，会说明', text('mihomo', 15) and idle() and sp()['mode'] == 'none', sp()['error']); ok('规则做好了', sp()['made'])
    for i, t in (('intl', '5G'), ('ai', '4G2'), ('cn', '4G1')): s.link('/split/to', {'id': i, 'to': t}); idle()
    ok('三类各走一张卡', [kind(i)['to'] for i in ('intl', 'ai', 'cn')] == ['5G', '4G2', '4G1'], sp()['kinds'])
    s.link('/care/splitview', {'id': 'ai'}); h = s.link('/stats/screen?page=splitto')['html']; ok('AI 选哪里：断线就停用', 'AI' in h and '暂时停用' in h and '跟随国外' in h and '[[op2]]卡 3' in h, h)
    s.link('/care/splitview', {'id': 'cn'}); h = s.link('/stats/screen?page=splitto')['html']; ok('国内选哪里：没有“停用”', '国内' in h and '停用' not in h and '默认' in h, h)
    s.link('/care/splitview', {'id': 'video'}); h = s.link('/stats/screen?page=splitto')['html']; ok('海外视频：不设就跟着国内国外', '海外视频' in h and '跟随国内和国外' in h and '停用' in h, h)

    go('back', 'sub:stsplit.html'); tap('split', 'stsplitdev'); ok('选择设备', at('stsplitdev.html') and text('Guest-Phone') and text('Secret') and text('跟随分流')); time.sleep(.4); s.shot('split-dev')
    time.sleep(.5); go('x:egof:' + B); ok('这台走哪里：写着名字', at('egress.html') and text('Guest-Phone') and text('跟随分流') and text('卡 3')); time.sleep(.4); s.shot('split-egress')
    dev = lambda m: [d['to'] for d in sp()['devices'] if d['mac'] == m]
    go('x:eg:sim:2'); ok('该设备仅使用卡 3', s.wait(lambda: dev(B) == ['4G2'], 8), sp()['devices']); ok('提示', s.wait(lambda: '仅使用卡 3' in s.state()['toast'], 4), s.state())
    time.sleep(2.5); go('x:eg:direct'); ok('改成照常，卡的设置去掉', s.wait(lambda: dev(B) == ['direct'] and all(d['line'] < 0 for d in s.link('/lan')['devices']), 8), sp()['devices'])
    go('back', 'back'); ok('分流页列出这台', at('stsplit.html') and text('Guest-Phone') and text('默认')); time.sleep(.6); s.shot('split-with-device')
    go('x:egof:' + B); time.sleep(2.5); go('x:eg:sim:1'); ok('改用卡 2', s.wait(lambda: dev(B) == ['4G1'], 8)); go('back'); ok('严格模式的开关和一句说明', text('严格模式') and text('不切换出口')); tap('split', '/split/strict'); ok('打开严格模式', s.wait(lambda: sp()['strict'], 8), sp()); idle(); time.sleep(.6); s.shot('split-strict')
    go('x:egof:' + B); ok('出口页说明断网', text('未连接时断网')); go('back'); tap('split', '/split/strict'); ok('关闭', s.wait(lambda: not sp()['strict'], 8)); idle()
    go('x:egof:' + B); time.sleep(2.5); go('x:eg:def'); ok('改回跟着分流', s.wait(lambda: dev(B) == [], 8), sp()['devices']); go('back')

    s.link('/proxy/rp/rule', {'index': -1, 'rule': {'type': 'DOMAIN-SUFFIX', 'value': 'google.com', 'to': '5G'}}); idle()
    go('back', 'sub:stsplit.html'); tap('split', 'strp.html'); ok('高级：规则与策略组', at('strp.html') and text('策略组') and text('国外') and text('规则')); time.sleep(.4); s.shot('rp')
    tap('rp', 'strprules'); ok('规则页', at('strprules.html') and text('规则集：海外 AI') and text('后缀：google.com') and text('其余流量')); time.sleep(.4); s.shot('rp-rules')
    n = [i for i, r in enumerate(rp()['rules']) if r['value'] == 'google.com'][0]; P = '"index":%d,' % n
    tap('rprules', P); ok('点一条停用', s.wait(lambda: rp()['rules'][n].get('off'), 8) and text('已停用'), rp()['rules']); idle()
    tap('rprules', P); ok('再点启用', s.wait(lambda: not rp()['rules'][n].get('off'), 8)); idle()
    go('back'); tap('rp', '"AI"'); ok('策略组页', at('strpg.html') and text('卡 3') and text('均无法连接时停用')); time.sleep(.4); s.shot('rp-group')
    go('back'); time.sleep(.6); k = act_of('rp', '/proxy/rp/reset'); go(f'x:sa:{k}', f'x:sa:{k}'); ok('恢复默认规则：自己写的没了，各走哪里不变', s.wait(lambda: not any(r['value'] == 'google.com' for r in rp()['rules']), 8) and [kind(i)['to'] for i in ('intl', 'ai', 'cn')] == ['5G', '4G2', '4G1'], rp()['rules'])
    ok('连接记录页：没分的时候说明', '未按目的地分流' in s.link('/stats/screen?page=rpconns')['html'])
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
