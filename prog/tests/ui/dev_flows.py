"""Links, bonding, networks by hand and messages while roaming, against topflow-linkd.   dev_flows.py RUNDIR SIM"""
import sys, time, json, urllib.request
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
def has(sel, t=8): return s.wait(lambda: s.rect(sel), t)
def toast(t, w=14): return s.wait(lambda: t in s.state()['toast'], w)
line = lambda i: {l['id']: l['on'] for l in s.link('/dev')['lines']}[i]
card = lambda i: {l['id']: l.get('card') for l in s.link('/dev')['lines']}[i]
def settled(): s.wait(lambda: s.link('/dev')['job']['state'] != 'running', 30); time.sleep(1.2)
try:
    s.unlock(); go('sub:settings.html', 'sub:sim.html'); ok('每张卡有开关', has('a[href="act:x:line:0"]') and s.rect('a[href="act:x:line:2"]') is not None); time.sleep(.5); s.shot('sim')
    go('x:line:1'); ok('关卡要点两次', line('4G1')); s.shot('sim-arm'); go('x:line:1'); ok('关 4G1', toast('卡 2 蜂窝数据已关闭') and not line('4G1'), s.state()); time.sleep(.5); s.shot('sim-off')
    s.dev(need={'bonded_with': ['zte_mwan3', 'zte_mwan4']}, mode='SMULTIWAN', breaks=True); time.sleep(4.5); go('x:line:2', 'x:line:2'); time.sleep(.2); s.shot('sim-run'); settled(); k = s.dev(); ok('再关 4G2，自动关聚合，5G 还在', not line('4G2') and k['mode'] == 'MULTIWAN' and k['links']['zte_mwan2'] and not k['stuck_routes'], k['links']); time.sleep(1); s.shot('sim-5g')
    go('x:line:0', 'x:line:0'); ok('最后一张无法关，说明原因', has('a[href="act:x:dv:dismiss"]')); s.shot('sim-last'); go('x:dv:dismiss'); ok('收起说明', s.wait(lambda: not s.rect('a[href="act:x:dv:dismiss"]'), 5))
    go('x:line:1'); ok('重新打开', toast('卡 2 蜂窝数据已打开') and line('4G1'), s.state()); settled(); go('x:line:2'); settled()
    go('x:line:0', 'x:line:0'); settled(); ok('关掉 5G 只用 4G', not line('5G') and line('4G1'), s.link('/dev')['lines']); go('back', 'sub:mobile.html'); time.sleep(1.5); s.shot('mobile-4g')
    ok('只开 4G 时蜂窝数据是开着的', s.rect('.sw.on') is not None)
    go('x:data', 'x:data'); ok('只开 4G 时能关蜂窝数据', s.wait(lambda: s.link('/dev')['data_off'], 5)); time.sleep(1.5); s.shot('mobile-4g-off')
    go('x:data'); ok('只开 4G 时能再打开', s.wait(lambda: not s.link('/dev')['data_off'], 5) and s.wait(lambda: s.rect('.sw.on') is not None, 5)); time.sleep(1)
    go('back', 'sub:sim.html', 'x:line:0'); settled(); ok('再打开 5G', line('5G'))
    ok('每张卡两个开关：整张卡和数据', has('a[href="act:x:card:1"]') and s.rect('a[href="act:x:card:0"]') is not None)
    go('x:card:1'); ok('彻底关闭要点两次', card('4G1')); go('x:card:1'); ok('彻底关闭 4G1', toast('卡 2 已关闭') and card('4G1') is False and line('4G1'), s.link('/dev')['lines']); settled(); time.sleep(.5); s.shot('sim-card-off')
    go('x:card:1'); ok('再打开整张卡', toast('卡 2 已打开') and card('4G1') and line('4G1'), s.link('/dev')['lines']); settled()
    s.dev(tune={"sig": {"78": [-92, 11.0], "41": [-97, 4.0], "28": [-78, 13.0], "1": [-88, 9.0]}, "all": "1,3,28,41,78,79", "bands": "1,3,28,41,78,79", "sets": [], "refuse": False})
    [go('back') for _ in range(4) if s.state()['page'] != 'settings.html']; go('sub:lock.html'); ok('频段页有信号优化', has('a[href="act:sub:tune.html"]')); go('sub:tune.html'); time.sleep(1); s.shot('tune')
    go('x:tune'); ok('要点两次', s.link('/dev')['job']['kind'] != 'tune' or s.link('/dev')['job']['state'] != 'running'); go('x:tune'); time.sleep(1.2); s.shot('tune-run')
    settled(); ok('找到最好的频段', s.link('/dev')['tune']['locked'] == 78, s.link('/dev')['tune']); time.sleep(1.5); s.shot('tune-done')
    go('x:untune'); ok('恢复全部频段', s.wait(lambda: s.link('/dev')['tune']['locked'] == 0, 6)); time.sleep(1)
    go('back', 'back', 'sub:sim.html')
    go('back', 'sub:link.html'); s.dev(need={}); time.sleep(.5); s.shot('link'); go('agg'); ok('打开聚合', toast('聚合已打开') and s.dev()['mode'] == 'SMULTIWAN', [s.state(), s.dev()['mode']]); settled(); go('agg'); ok('关聚合要点两次', s.dev()['mode'] == 'SMULTIWAN'); go('agg'); time.sleep(.3); s.shot('link-run'); ok('关闭聚合', toast('聚合已关闭') and s.dev()['mode'] == 'MULTIWAN', s.state())
    fan = lambda: (lambda c: (c['fan']['mode'], c['fan']['pwm'], [x['pwm'] for x in c['custom_curve']]))(json.loads(urllib.request.urlopen(f'http://127.0.0.1:{s.port}/state').read())['cooling']); old = fan()[2]
    settled(); go('back', 'sub:cool.html', 'fan:always_on'); ok('风扇常开', s.wait(lambda: fan()[0] == 'always_on'), fan()); time.sleep(1); go('fan:off'); ok('关闭风扇', toast('风扇已关闭') and fan() == ('custom', 0, [0, 0, 255]), fan()); time.sleep(6); s.shot('fan-off'); go('fan:custom'); ok('再用曲线，还是原来那条', s.wait(lambda: fan()[0] == 'custom' and fan()[2] == old), fan()); time.sleep(1)
    s.dev(need={'dead': ['zte_mwan2']}, mode='MULTIWAN'); settled(); go('back', 'sub:mobile.html'); has('a[href="act:x:guard"]'); time.sleep(.5); s.shot('mobile'); go('x:guard'); ok('漫游收短信开关', s.wait(lambda: s.link('/dev')['sms']['guard'], 4)); time.sleep(.5); s.shot('mobile-guard'); go('x:guard'); s.wait(lambda: not s.link('/dev')['sms']['guard'], 4); s.dev(need={})
    go('sub:nets.html'); time.sleep(.5); s.shot('nets'); go('x:dv:scan'); ok('搜网要点两次', not s.dev()['scan']); go('x:dv:scan'); time.sleep(.3); s.shot('nets-run'); ok('列出网络', has('a[href="act:x:pick:1"]', 12)); time.sleep(1); s.shot('nets-list')
    go('x:pick:2'); ok('无法用的点了没反应', '再次轻点' not in s.state()['toast']); go('x:pick:1'); s.shot('nets-arm'); go('x:pick:1'); ok('登记', toast('已注册') and s.dev()['nsm'] == 'manual_select', s.state()); time.sleep(.6); s.shot('nets-picked'); go('x:dv:auto'); ok('改回自动', toast('已恢复自动') and s.dev()['nsm'] == 'auto_select', s.state())
    s.dev(reg='manual_fail'); go('x:pick:1', 'x:pick:1'); ok('登记不上说明原因', has('a[href="act:x:dv:dismiss"]', 12)); s.shot('nets-bad'); go('x:dv:dismiss')
    s.test({'state': {'net': {'type': 'SA', 'roaming': 'Roaming'}}}); s.act('back'); s.act('back'); s.act('back'); s.shot('home'); go('sub:sms.html'); ok('SA 漫游时短信页有提示', has('a[href="act:x:dv:sms"]', 6)); s.shot('sms'); go('x:dv:sms'); ok('临时切换', toast('可接收短信', 5) or ['zte_nwinfo_api', 'nwinfo_set_netselect', {'net_select': 'LTE_AND_5G'}] in s.dev()['calls'], [s.link('/dev')['job'], s.dev()['calls'][-5:]])
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
