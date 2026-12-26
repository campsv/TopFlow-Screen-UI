"""网络数据 pages, laid out by topflow-linkd's /stats/screen.   stats_flows.py RUNDIR SIM   (SIM with topflow-linkd next to it)"""
import sys, time, json, struct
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
def text(t, w=8):
    def f():
        s.cmd(f"html {run}/out/_now.html")
        try: return t in open(run + '/out/_now.html').read()
        except OSError: return False
    return s.wait(f, w)
def dns_answer(name, ip):
    q = b''.join(bytes([len(x)]) + x.encode() for x in name.split('.')) + b'\0'
    return struct.pack('>HHHHHH', 7, 0x8180, 1, 1, 0, 0) + q + struct.pack('>HH', 1, 1) + b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 60, 4) + bytes(int(x) for x in ip.split('.'))
CT = 'ipv4     2 tcp      6 7440 ESTABLISHED src={s} dst={d} sport={p} dport=443 packets=10 bytes={u} src={d} dst=10.0.0.2 sport=443 dport={p} packets=20 bytes={dn} [ASSURED] mark=0 zone=0 use=2\n'
def ct(*rows): open(run + '/card/conntrack', 'w').write(''.join(CT.format(s=a, d=b, p=c, u=u, dn=dn) for a, b, c, u, dn in rows))
summ = lambda: s.link('/stats?part=summary')
MAC = '32:03:f1:e9:5c:ab'
try:
    [open(run + f'/card/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    ct(('192.168.0.101', '1.2.3.4', 50000, 1000, 50000)); time.sleep(1.5)
    open(run + '/card/dns0.bin', 'wb').write(dns_answer('v26.douyinvod.com', '1.2.3.4')); time.sleep(.6)
    ct(('192.168.0.101', '1.2.3.4', 50000, 3000, 80050000))
    s.unlock(); go('sub:settings.html'); ok('设置里访客网络、eSIM、场景不再单列', not any(has(f'a[href="act:sub:{x}.html"]', .3) for x in ('guest', 'esim', 'scenes', 'usage'))); ok('设置里有网络数据', has('a[href="act:sub:data.html"]')); go('sub:data.html')
    ok('总览：今天、本月、累计', text('累计') and has('.sd .duo')); time.sleep(.5); s.shot('hub')
    go('sub:strank.html'); ok('排行：设备在前', text('Secret', 12), open(run + '/out/_now.html').read()[-800:]); time.sleep(.4); s.shot('rank-dev')
    go('x:sa:1'); ok('换成按卡', text('三张卡合计')); time.sleep(.4); s.shot('rank-card')
    go('x:sa:2'); ok('换成网站和应用', text('抖音')); time.sleep(.4); s.shot('rank-site')
    go('x:sa:6'); ok('累计', text('抖音')); go('x:sa:0'); ok('回到设备', text('Secret'))
    go('x:sa:7'); ok('点设备进详情', s.wait(lambda: s.state()['page'] == 'stdev.html', 5) and text('用量上限'), s.state()); time.sleep(.4); s.shot('device')
    go('x:sa:1'); ok('设每天 2 GB 上限', s.wait(lambda: s.link('/stats?part=device&mac=' + MAC.replace(':', '%3A'))['cap'].get('bytes') == 2 << 30, 5), s.link('/stats?part=device&mac=' + MAC.replace(':', '%3A'))['cap'])
    ok('提示已保存', s.wait(lambda: '上限已保存' in s.state()['toast'], 5)); time.sleep(.6); s.cmd('swipe 300 400 300 100 260'); time.sleep(.6); s.shot('device-cap')
    go('x:sa:0'); ok('改回不限', s.wait(lambda: not s.link('/stats?part=device&mac=' + MAC.replace(':', '%3A'))['cap'].get('bytes'), 5))
    go('back', 'back', 'sub:usage.html'); ok('流量：一张卡的 24 小时、30 天、7 天', text('最近 30 天') and text('最近 7 天') and has('.sd .bars')); time.sleep(.4); s.shot('traffic'); s.cmd('swipe 300 400 300 60 260'); time.sleep(.6); s.shot('traffic2')
    go('x:acc:1'); ok('换到卡 2', text("seg-on'>卡 2") or text('seg-on">卡 2')); ok('卡 2 的内容也换了', s.wait(lambda: text('最近 30 天'), 5)); go('x:acc:3'); ok('月报在同一页', text('月合计') and text('各卡用量')); time.sleep(.4); s.shot('traffic-month'); go('x:acc:0')
    go('back', 'back', 'sub:check.html', 'sub:stquality.html'); ok('质量页', text('可用率') and not text('断线切换', 1)); time.sleep(.4); s.shot('quality')
    go('back', 'back', 'sub:link.html'); ok('断线切换和聚合在一页', text('卡 1 异常时自动切换') and has('a[href="act:agg"]')); time.sleep(.4); s.shot('failover')
    go('x:sa:0'); ok('关自动选线要点两次', summ()['failover']['on'] and s.wait(lambda: s.state()['toast'] != '', 3))
    go('x:sa:0'); ok('关自动选线', s.wait(lambda: not summ()['failover']['on'], 5), summ()['failover'])
    time.sleep(1); go('x:sa:0'); ok('再打开不用确认', s.wait(lambda: summ()['failover']['on'], 5))
    F = lambda: summ()['failover']['cards']
    ok('写着每张卡断线后', text('各卡断线后') and text('切换至卡 2')); go('x:sa:1'); ok('卡 2 不当替补', s.wait(lambda: not F()[1]['use'], 5), F()); ok('说明跟着变', text('切换至卡 3', 8)); time.sleep(.4); s.cmd('swipe 300 400 300 120 260'); time.sleep(.6); s.shot('quality-standin')
    go('x:sa:1'); ok('再打开', s.wait(lambda: F()[1]['use'], 5), F())
    go('back', 'back', 'sub:signal.html', 'sub:check.html'); ok('基站在网络检测里', has('a[href="act:sub:stsignal.html"]')); go('sub:stsignal.html'); ok('信号页', text('信号强度 7 天')); time.sleep(.4); s.shot('signal')
    go('back', 'sub:stnbr.html'); ok('周边小区页', text('扫描周边小区')); time.sleep(.4); s.shot('nbr')
    go('back', 'sub:speed.html', 'sub:stspeeds.html'); ok('测速记录页', text('每天定时测速')); go('x:sa:0'); ok('打开定时测速', s.wait(lambda: summ()['sched']['on'], 5), summ()['sched'])
    ok('能选几点', text('6:00')); time.sleep(.5); s.shot('speeds'); go('x:sa:3'); ok('改成 6 点', s.wait(lambda: summ()['sched']['hour'] == 6, 5), summ()['sched']); go('x:sa:0')
    s.dev(clients=[{"mac": MAC, "name": "Secret", "ip": "192.168.0.101"}, {"mac": "aa:bb:cc:00:11:22", "name": "Guest-Phone", "ip": "192.168.0.50"}])
    go('back', 'back', 'back', 'sub:data.html'); ok('总览有新设备提醒', text('新设备已连接', 14)); time.sleep(.5); s.shot('hub-new')
    go('x:sa:0'); ok('好', s.wait(lambda: summ()['news'] == [], 5)); ok('提醒收起', s.wait(lambda: not text('有新设备', 1), 15))
    s.link('/quit', {}); time.sleep(1); go('sub:strank.html')
    time.sleep(12); s.shot('down')
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
