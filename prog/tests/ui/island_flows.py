"""The island, the carrier marks and the network names.   island_flows.py RUNDIR SIM"""
import copy, json, os, sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim, ROOT
from PIL import Image
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
isl = lambda t, w=9: s.wait(lambda: t in s.state()['island'], w)
gone = lambda w=9: s.wait(lambda: not s.state()['island'], w) and (time.sleep(.5) or True)
def rest(n): time.sleep(.6); s.shot(n)
def px(name, x, y): return Image.open(f'{run}/out/{name}.png').convert('RGB').getpixel((x, y))
S0 = json.load(open(ROOT + '/tests/ui/sample_state_mu5252.json'))
def modems(**by):      # modems(m4G1=dict(net=..., wwan=...))
    m = copy.deepcopy(S0['modems'])
    for x in m:
        for k, v in by.get('m' + x['id'], {}).items(): x[k].update(v)
    s.test({'state': {'modems': m}})
html = lambda: (s.html('page'), open(run + '/out/page.html').read())[1]
try:
    s.unlock(); s.wait(lambda: s.link('/dev').get('lines'), 8); time.sleep(.5)
    ok('刚打开时不报旧消息', not s.state()['island'], s.state()); h = html()
    ok('首页的 4G 卡用图标', 'url(op-csl)' in h and 'url(op-china-mobile)' in h and '>csl' not in h); s.shot('base')
    r = s.rect('.ho .opl'); im = Image.open(f'{run}/out/base.png').convert('RGB'); ok('图标没有白底', r and all(max(im.getpixel((x, y))) < 120 for x in (r[0], r[0] + r[2] - 1) for y in (r[1], r[1] + r[3] - 1)), r)
    # events
    s.test({'state': {'battery': {'charger_connect': 1}}}); ok('接上充电器', isl('正在充电')); rest('charge'); ok('岛是黑的', px('charge', 160, 8) == (0, 0, 0), px('charge', 160, 8)); ok('过一会儿自己收起', gone()); s.shot('after')
    ok('收起后和原来一样', all(px('after', x, y) == px('base', x, y) for x in range(120, 180, 5) for y in range(30, 70, 3)))
    s.test({'state': {'battery': {'charger_connect': 0}}}); ok('拔掉充电器', isl('已断开充电器')); rest('unplug')
    s.test({'state': {'battery': {'percent': 19}}}); ok('低电量，接着上一条出来', isl('电量低', 12), s.state()); rest('low');
    s.test({'state': {'thermal': {'protection': {'active': True}}}}); ok('过热', isl('设备过热', 9), s.state()); rest('hot'); s.test({'state': {'thermal': S0['thermal']}}); isl('温度已恢复正常'); s.test({'state': {'battery': S0['battery']}}); gone(12)
    modems(m4G1=dict(wwan={'status': 'disconnected'})); ok('卡断开', isl('卡 2 已断开', 12), s.state()); rest('down')
    x, y, w, hh = 160, 28, 0, 0; s.cmd(f'hold {x} {y} 45'); ok('点岛打开 SIM 卡页', s.wait(lambda: s.state()['page'] == 'sim.html', 4), s.state()); ok('点了就收起', gone(3))
    modems(); ok('卡连上', isl('卡 2 已连接', 12), s.state()); rest('up'); gone(); go('back')
    ok('短暂断一下不报', (gone(), modems(m4G2=dict(wwan={'status': 'disconnected'})), time.sleep(1.5), modems(), time.sleep(4))[0] and not s.state()['island'], s.state())
    m = copy.deepcopy(S0['net']); s.test({'state': {'net': dict(m, roaming='Roaming')}}); ok('漫游不提醒', not isl('漫游', 6), s.state()); s.test({'state': {'net': m}}); time.sleep(4); gone()
    c = copy.deepcopy(S0['clients']); key = next(k for k in c if isinstance(c[k], list) and c[k])
    new = dict(c[key][0], mac='d2:11:22:33:44:55', name='小明的 iPhone', ip='192.168.0.77'); c[key].append(new)
    s.test({'state': {'clients': c}}); ok('新设备', isl('小明的 iPhone', 6), s.state()); rest('device')
    # a drag sends it away, then it comes back
    s.cmd('swipe 300 200 60 200 220'); s.shot('drag'); time.sleep(.5); ok('翻页后还在', s.state()['island'] != '', s.state()); s.shot('dragged'); gone(); s.test({'state': {'clients': S0['clients']}}); time.sleep(.8)
    s.test({'state': {'clients': c}}); time.sleep(3); ok('半小时内回来不再报', not s.state()['island'], s.state())
    # messages, and what is running
    go('sub:settings.html', 'sub:screen.html', 'batpct'); s.shot('screen'); go('x:press:1') if s.rect('a[href="act:x:press:1"]') else None; time.sleep(.6); s.shot('message'); ok('操作提示也在岛上', s.state()['toast'] == s.state()['island'], s.state())
    go('batpct', 'back', 'sub:sim.html', 'sub:esim.html'); B = 'x:esim:8985200000000000456'; s.wait(lambda: s.rect(f'a[href="act:{B}"]'), 12); go(B, 'x:es:on'); s.card(busy=12); go('x:es:on', 'back')
    ok('切 eSIM 时离开页面，状态栏有小岛', s.wait(lambda: s.state()['live'] == 'eSIM', 6), s.state()); s.shot('live')
    ok('没做成也有提示，小岛没了', isl('操作失败', 12) and s.wait(lambda: not s.state()['live'], 5), s.state()); s.shot('done')
    go('sub:esim.html', B, 'x:es:on'); s.card(busy=12); go('x:es:on', 'back'); s.wait(lambda: s.state()['live'] == 'eSIM', 6); s.cmd('hold 160 13 45'); ok('点小岛回到那一页', s.wait(lambda: s.state()['page'] == 'esim.html', 4), s.state()); s.wait(lambda: s.link()['job']['state'] != 'running', 12); go('back')
    go('back') if s.state()['page'] == 'sim.html' else None
    time.sleep(1); go('sub:mobile.html', 'sub:nets.html', 'x:dv:scan', 'x:dv:scan'); s.wait(lambda: s.rect('a[href="act:x:pick:1"]'), 20); time.sleep(.4); s.shot('nets'); h = html(); ok('选网络有图标，制式统一', 'url(op-china-unicom)' in h and '中国联通' in h and '中国电信' in h and 'CHN-CT' not in h and '5G NSA' not in h and 'LTE' not in h, h[:600])
    go('back', 'back', 'back')
    # names of networks
    def gen(**n): s.test({'state': {'net': dict(S0['net'], **n)}}); time.sleep(1.1); h = html(); return h
    go('back') if s.state()['page'] else None
    go('sub:signal.html'); h = gen(); ok('信号页不写运营商的名字', 'url(op-china-mobile)' in h and 'CMHK' not in h); ok('没有老写法', not any(t in h for t in ('NSA', 'LTE', 'EN-DC', '5GA', ' SA')), [t for t in ('NSA', 'LTE', 'EN-DC', '5GA', ' SA') if t in h])
    gone(); gen(type='LTE'); s.shot('gen4'); gen(type='WCDMA'); s.shot('gen3'); h = gen(type='SA', nrca='0,1,1,1,1,60,0,-80,-10,20,0;1,2,1,1,2,100,0,-80,-10,20,0;'); s.shot('gen5p'); ok('5G+', '5G+' in h, h[h.find('载波') - 80:h.find('载波') + 40])
    # a long mark gets the width it needs in the status bar, a round one stays as it was
    def bar(n):          # columns of the left part of the bar that differ from the ground, up to the first wide gap
        im = Image.open(f'{run}/out/{n}.png').convert('RGB'); g = im.getpixel((2, 13)); c = [x for x in range(4, 70) if any(sum(abs(a - b) for a, b in zip(im.getpixel((x, y)), g)) > 60 for y in range(4, 23))]
        e = c[0]
        for x in c:
            if x - e > 3: break
            e = x
        return e - c[0] + 1
    modems(m5G=dict(sim={'imsi': ''})); gen(mcc=302, mnc=220, operator='TELUS'); gone(); s.shot('long'); gen(mcc=302, mnc=720, operator='Rogers'); gone(); s.shot('round'); ok('状态栏里长条图标放宽', bar('long') >= 38 and 14 <= bar('round') <= 19, (bar('long'), bar('round')))
    h = gen(mcc=999, mnc=99, operator='<Foo> Tel'); s.shot('unknown'); ok('没有图标的写名字', '&lt;Foo&gt; Tel' in h)
    s.test({'state': {'net': S0['net']}}); time.sleep(1); go('back')
    # the switch
    go('sub:settings.html', 'sub:screen.html', 'island'); gone(); s.test({'state': {'battery': {'charger_connect': 1}}}); time.sleep(2.5); ok('关掉就不提示', not s.state()['island'], s.state()); ok('设置存下来', 'island=0' in open(run + '/devui.conf').read()); go('island')
finally: rc = s.close()
err = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in err and 'runtime error' not in err, err[-1500:])
print('失败', bad); sys.exit(bad > 0)
