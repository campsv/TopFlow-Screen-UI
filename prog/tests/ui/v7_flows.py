"""Accounts per card, exit check, redial, upkeep, log and masts.   v7_flows.py RUNDIR SIM"""
import sys, time, json
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0; G = 1 << 30
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
def has(sel, t=8): return s.wait(lambda: s.rect(sel), t)
def toast(t, w=14): return s.wait(lambda: t in s.state()['toast'], w)
def idle(): s.wait(lambda: s.link('/dev')['job']['state'] != 'running', 30); time.sleep(1.1)
acc = lambda i: s.link('/dev')['accounts'][i]
mods = lambda k, **v: s.dev(modems=[dict(m, **v) if i == k else m for i, m in enumerate(s.dev()['modems'])])
def page(t): return s.wait(lambda: s.state()['page'].endswith(t), 4)
try:
    s.unlock(); s.wait(lambda: acc(0)['known'], 8); s.link('/dev/plan', {'id': '5G', 'bytes': 100 * G, 'on': True, 'ratio': 80}); time.sleep(5); s.shot('home')
    go('x:use:0'); time.sleep(.6); s.shot('usage'); go('x:acc:1'); time.sleep(.4); s.shot('usage-4g1-empty')
    go('sub:plan.html'); time.sleep(.4); s.shot('plan'); go('x:edit:quota'); page('input.html'); s.shot('quota'); s.type('10') if hasattr(s, 'type') else None
    s.act('x:ok') if s.rect('a[href="act:x:ok"]') else None
    ok('给 4G1 填 10 GB，5G 的不变', s.wait(lambda: acc(1)['plan'] == 10 * G, 6) and acc(0)['plan'] == 100 * G, s.link('/dev')['accounts'])
    s.link('/dev/used', {'id': '4G1', 'bytes': int(8.5 * G)}); go('sub:day.html'); time.sleep(.3); s.shot('day'); go('x:day:20'); ok('清零日只改 4G1', s.wait(lambda: acc(1)['day'] == 20, 6) and acc(0)['day'] != 20, s.link('/dev')['accounts'])
    go('back'); time.sleep(4.5); s.shot('usage-near'); s.link('/dev/used', {'id': '4G1', 'bytes': int(9.8 * G)}); time.sleep(4.5); s.shot('usage-over'); go('back'); time.sleep(1); s.shot('home-alert')
    s.link('/dev/plan', {'id': '4G1', 'bytes': 10 * G, 'on': False})
    ok('首页三张卡各一行', all(s.rect(f'a[href="act:x:use:{i}"]') for i in range(3))); go('x:use:1'); time.sleep(.5); s.cmd(f'html {run}/out/use2.html'); h = open(run + '/out/use2.html').read(); ok('点卡 2 看的是卡 2 的流量', '9.8 GB' in h and '共' not in h.split('9.8 GB')[0][-60:], h[-600:]); go('back')
    go('sub:signal.html'); time.sleep(.3); go('sub:check.html', 'sub:exit.html'); time.sleep(.3); s.shot('exit-run'); ok('打开就自动测', s.wait(lambda: s.link('/dev')['exit']['ip'] == '203.0.113.9', 12)); idle(); s.shot('exit')
    s.link('/dev/probes', {'list': [{'name': '快', 'host': '127.0.0.1'}, {'name': '通不了的网站', 'host': 'nothing.invalid'}]}); go('x:exit'); idle(); time.sleep(.5); s.shot('exit-own')
    s.card(power=[]); go('x:redial'); ok('重拨要点两次', not s.card()['power']); s.shot('redial-arm'); go('x:redial'); time.sleep(.2); s.shot('redial-run'); ok('重拨', toast('重新连接', 20) and s.card()['power'] == ['radio1', 'radio0'], [s.state(), s.card()['power']])
    mods(1, up=False); time.sleep(.9); mods(1, up=True); s.dev(thermal=2); time.sleep(.9); s.dev(thermal=0); mods(0, pci=91, rsrp=-71, cid=123456789012); time.sleep(.9)
    go('back', 'back', 'back', 'sub:settings.html', 'sub:maint.html'); time.sleep(.8); s.shot('maint'); s.cmd('swipe 300 420 300 120 260'); time.sleep(.6); s.shot('maint2')
    go('x:share'); ok('状态接口', toast('状态接口已打开') and s.link('/dev')['share'], s.state()); time.sleep(.6); s.shot('maint-share'); go('x:share')
    go('x:ssh'); ok('没有 SSH 就说明', toast('未提供 SSH', 3), s.state()); go('x:adb'); ok('ADB 开关要点两次', toast('ADB', 3), s.state()); go('x:adb'); time.sleep(1.5); go('x:factory'); s.shot('factory-arm'); go('x:factory'); ok('不是这台设备就不切', toast('请重新安装', 6) or toast('切换失败', 3), s.state())
    go('x:routes', 'x:routes'); ok('重新整理线路', toast('线路已修复', 25), s.state())
    go('sub:log.html'); time.sleep(.8); s.shot('log'); ok('记录页', has('.lgr')); go('x:clear:log', 'x:clear:log'); ok('清除记录', has('.blank', 5)); s.shot('log-empty')
    go('back', 'back', 'sub:screen.html'); go('x:night'); ok('夜间静默', toast('夜间静默：', 3) and has('a[href="act:x:night"] .sw.on')); s.shot('night'); go('x:night'); ok('关掉恢复', toast('夜间静默已关闭', 3)); go('x:press:2'); ok('双击电源键：换节点', s.wait(lambda: s.link('/dev')['screen'].get('sleep_double_press') == 'node', 5)); go('x:press:1'); ok('双击电源键：重拨', s.wait(lambda: s.link('/dev')['screen'].get('sleep_double_press') == 'redial', 5)); s.shot('screen')
    go('back', 'back', 'sub:signal.html', 'sub:find.html'); time.sleep(3.5); s.shot('find')
    go('back', 'back', 'sub:wifi.html', 'sub:guest.html'); time.sleep(.5)
    if s.rect('a[href="act:x:gtime:-1"]'): go('x:gtime:-1'); ok('访客当天', s.wait(lambda: s.link('/dev')['guest_today'], 6)); time.sleep(.5); s.shot('guest')
    s.card(power=[]); s.cmd('key short'); time.sleep(.5); s.cmd('key short'); s.cmd('key short'); time.sleep(.4); s.shot('press'); ok('熄屏双击就重拨', s.wait(lambda: s.card()['power'] == ['radio1', 'radio0'], 10), s.card()['power'])
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
