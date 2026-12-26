"""App 2.3: 网络数据 — totals, rankings, each card and device, quality and failover, cells, neighbours, speed history, export.   app3_flows.py RUNDIR WWW LINKD"""
import json, os, struct, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
def dns_answer(name, ip):
    q = b''.join(bytes([len(x)]) + x.encode() for x in name.split('.')) + b'\0'
    return struct.pack('>HHHHHH', 7, 0x8180, 1, 1, 0, 0) + q + struct.pack('>HH', 1, 1) + b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 60, 4) + bytes(int(x) for x in ip.split('.'))
CT = 'ipv4     2 tcp      6 7440 ESTABLISHED src={s} dst={d} sport={p} dport=443 packets=10 bytes={u} src={d} dst=10.0.0.2 sport=443 dport={p} packets=20 bytes={dn} [ASSURED] mark=0 zone=0 use=2\n'
p = Phone(run, www, linkd)
def ct(*rows): open(run + '/card/conntrack', 'w').write(''.join(CT.format(s=a, d=b, p=c, u=u, dn=dn) for a, b, c, u, dn in rows))
def go(*a):
    for x in a: p.tap(x)
st = lambda q: json.load(p.url(LP, '/stats?' + q))
MAC = '32:03:f1:e9:5c:ab'
try:
    [open(run + f'/card/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    ct(('192.168.0.101', '1.2.3.4', 50000, 1000, 50000)); time.sleep(1.5)
    open(run + '/card/dns0.bin', 'wb').write(dns_answer('v26.douyinvod.com', '1.2.3.4')); time.sleep(.6)
    ct(('192.168.0.101', '1.2.3.4', 50000, 3000, 80050000))
    m = p.dev()['modems']; m[0]['rx'] += 3 << 30; m[0]['tx'] += 1 << 30; p.dev(modems=m)
    p.login(); p.page.wait_for_timeout(1200)
    go('tab:more'); ok('设置里有网络数据', p.has('[data-a="go:data"]')); go('go:data')
    ok('总览：今天、本月、累计', p.until(lambda: '累计' in p.text() and 'GB' in p.text()), p.text()[:500]); p.shot('data')
    go('go:strank'); ok('设备排行', p.until(lambda: 'Secret' in p.text() and '100%' in p.text()), p.text()[:500]); p.shot('rank')
    go('stk:card'); ok('卡排行', p.until(lambda: '三张卡合计' in p.text()), p.text()[:500])
    go('stk:site'); ok('网站和应用', p.until(lambda: '抖音' in p.text()), p.text()[:500]); p.shot('rank-site')
    go('stp:total'); ok('累计', p.until(lambda: '抖音' in p.text())); go('stk:dev', 'stp:today')
    go('go:stdev:' + MAC); ok('设备详情', p.until(lambda: '用量上限' in p.text() and '抖音' in p.text()), p.text()[:600]); p.shot('stdev')
    go('stcap:1'); ok('设每天 2 GB 上限', p.says('上限已改为每天 2 GB') and st('part=device&mac=' + MAC)['cap']['bytes'] == 2 << 30, p.toast())
    go('stcap:0'); ok('改回不限', p.says('已改为不限') and not st('part=device&mac=' + MAC)['cap']['bytes'])
    go('back', 'back', 'go:usage'); ok('流量页：今天、累计、柱状图', p.until(lambda: '最近 12 个月' in p.text() and '4 GB' in p.text()), p.text()[:600]); p.shot('stcard')
    go('uline:4G1'); ok('换到卡 2', p.until(lambda: p.page.locator('[data-a="uline:4G1"].on').count() == 1 and '最近 30 天' in p.text() and '最近 7 天' in p.text())); p.shot('stcard2')
    go('uline:all'); ok('月报在同一页', p.until(lambda: '月合计' in p.text() and '各卡用量' in p.text()), p.text()[:400]); p.shot('stmonth')
    go('back', 'go:stq'); ok('质量：可用率与延迟', p.until(lambda: '24 小时可用率' in p.text() and '平均延迟 30 ms' in p.text()), p.text()[:600]); p.shot('stq')
    go('stfo'); ok('关自动选线先问', p.has('.sheet')); p.yes(); ok('关自动选线', p.says('断线切换已关闭') and not st('part=summary')['failover']['on'])
    go('stfo'); ok('再打开', p.says('断线切换已打开') and st('part=summary')['failover']['on'])
    F = lambda: st('part=summary')['failover']['cards']
    go('stsub:4G1'); ok('卡 2 不当替补', p.says('卡 2 已取消备用卡') and not F()[1]['use'] and p.until(lambda: '切换至卡 3' in p.text()), F()); p.shot('stq-standin'); go('stsub:4G1'); ok('再打开卡 2', p.says('卡 2 已设为备用卡') and F()[1]['use'])
    go('tab:net', 'go:stcells'); ok('基站列表', p.until(lambda: 'PCI 88' in p.text()), p.text()[:500]); p.shot('stcells')
    go('tab:more', 'go:data', 'go:stnbr'); ok('周边小区', p.until(lambda: '扫描周边小区' in p.text())); go('stnbr'); ok('开始扫描', p.says('开始扫描'), p.toast()); go('stnbr'); p.says('已停止扫描')
    go('back', 'go:stsp'); ok('测速记录', p.until(lambda: '每天定时测速' in p.text())); go('stsched'); ok('打开定时测速', p.says('每天 4:00 测速') and st('part=speeds')['sched']['on'])
    go('sthour:6'); ok('改成 6 点', p.says('已改为每天 6:00') and st('part=speeds')['sched']['hour'] == 6); p.shot('stsp'); go('stsched'); p.says('定时测速已关闭')
    go('go:stexp'); p.shot('stexp'); go('stexp:devices'); ok('导出设备流量', p.until(lambda: any(n == 'share' for n, a in p.asked)), p.asked)
    sh = [a for n, a in p.asked if n == 'share'][-1]; ok('表格名字和内容', sh['name'].startswith('topflow-traffic-devices-') and sh['name'].endswith('.csv') and 'Secret' in sh['text'] and sh['text'].startswith('\ufeffdate,device'), sh)
    n = len(p.asked); go('stexp:outages'); ok('没有数据就说，有就导出', p.says('还没有断网记录的数据') or p.until(lambda: len(p.asked) > n and p.asked[-1][0] == 'share' and p.asked[-1][1]['text'].startswith('\ufeffcard,start'), 5), [p.toast(), p.asked[-1:]])
    go('streset:speeds'); ok('清除要确认', p.has('.sheet')); p.yes(); ok('清除', p.says('测速记录已清除'))
    p.dev(clients=[{"mac": MAC, "name": "Secret", "ip": "192.168.0.101"}, {"mac": "aa:bb:cc:00:11:22", "name": "Guest-Phone", "ip": "192.168.0.50"}])
    go('back'); ok('新设备提醒', p.until(lambda: '新设备已连接' in p.text() and 'Guest-Phone' in p.text(), 25), p.text()[:500]); p.shot('data-new')
    go('stack'); ok('好', p.until(lambda: '新设备已连接' not in p.text()) and st('part=summary')['news'] == [])
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
