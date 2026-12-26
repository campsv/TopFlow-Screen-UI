"""App 2.0: the mobile data switch over all cards, 4G cards off for good, 全球网测, proxy, each device's way out and limits.   app2_flows.py RUNDIR WWW LINKD"""
import json, os, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd)
def go(*a):
    for x in a: p.tap(x)
posts = lambda path: [b for q, b in p.sent if q == path]
MAC = 'a4:83:e7:11:22:33'
try:
    p.login(); p.page.wait_for_timeout(1500)
    # —— 卡开关和蜂窝数据
    go('go:sim'); ok('每张卡两个开关', p.has('[data-a="line:1"]') and p.has('[data-a="card:1"]') and '启用此号码' in p.text() and '关闭蜂窝数据后，仍可接收短信' in p.text(), p.text()[:600])
    go('line:1'); ok('只关数据先说明卡还在网上', '短信正常接收' in p.page.locator('.sheet').inner_text()); p.yes(); ok('关 4G1 的数据，射频不动', p.says('卡 2 蜂窝数据已关闭') and (open(run + '/card/cfun1').read().strip() if os.path.exists(run + '/card/cfun1') else '1') != '4', p.toast()); p.gone('.alert', 20000)
    go('line:1'); ok('再打开 4G1 的数据', p.says('卡 2 蜂窝数据已打开', 30000), p.toast()); p.gone('.alert', 20000)
    go('card:1'); ok('彻底关闭先说明射频也关', '无法接收短信' in p.page.locator('.sheet').inner_text()); p.yes(); ok('彻底关闭 4G1', p.says('卡 2 已关闭', 30000) and open(run + '/card/cfun1').read().strip() == '4', p.toast()); p.gone('.alert', 20000); p.shot('sim-4g-off'); ok('写着已彻底关闭', '号码已停用' in p.text())
    go('card:1'); ok('再打开整张卡，射频也开', p.says('卡 2 已打开', 30000) and open(run + '/card/cfun1').read().strip() == '1', p.toast()); p.gone('.alert', 20000)
    go('line:0'); p.yes(); ok('关掉 5G，只留 4G', p.says('卡 1 蜂窝数据已关闭', 30000) and not p.lnk()['lines'][0]['on'], p.toast()); p.gone('.alert', 20000)
    go('go:mobile'); ok('只开 4G 时蜂窝数据是开着的', p.until(lambda: p.page.locator('[data-a="data"][aria-checked="true"]').count() == 1) and '卡 2、卡 3' in p.text(), p.text()[:900]); p.shot('net-4g')
    n = len([1 for q, b in p.sent if q == '/control' and b['action'] == 'cellular.disconnect'])
    go('data'); p.yes(); ok('只开 4G 时能关', p.until(lambda: p.lnk()['data_off']) and p.says('蜂窝数据已关闭') and len([1 for q, b in p.sent if q == '/control' and b['action'] == 'cellular.disconnect']) == n, p.lnk().get('data_off')); p.gone('.alert', 20000)
    ok('关了显示已断开', p.until(lambda: p.page.locator('[data-a="data"][aria-checked="false"]').count() == 1)); p.shot('net-4g-off')
    go('data'); ok('只开 4G 时能再打开', p.until(lambda: not p.lnk()['data_off']) and p.until(lambda: p.page.locator('[data-a="data"][aria-checked="true"]').count() == 1)); p.gone('.alert', 20000)
    go('go:sim', 'line:0'); ok('再打开 5G', p.says('卡 1 蜂窝数据已打开', 30000)); p.gone('.alert', 20000)
    # —— 全球网测
    os.makedirs(run + '/bin', exist_ok=True); open(run + '/bin/speedtaier', 'w').write('#!/bin/sh\necho "$@" > "$(dirname "$0")/args"\nsleep 2\necho \'{"DataUsageBytes":123456789,"Error":"","Tests":[{"Status":"ok","Node":{"City":"深圳","Operator":"移动"},"IdleLatency":{"MedianMs":12.5,"JitterMs":1.2},"Download":{"Mbps":512.3},"Upload":{"Mbps":61.7}}]}\'\n'); os.chmod(run + '/bin/speedtaier', 0o755)
    go('tab:net', 'go:speed', 'x:spsrv:1'); p.shot('speed-taier'); go('speed'); ok('全球网测', p.until(lambda: '测速完成' in p.text(), 30) and '512' in p.text() and '深圳' in p.text(), p.text()[:600]); ok('全球网测的参数', '--json' in open(run + '/bin/args').read()); p.shot('speed-taier-done'); go('back')
    # —— 代理
    go('tab:more', 'go:proxy'); ok('代理页', p.has('[data-a="px:add"]') and '暂无节点' in p.text(), p.text()[:500]); p.shot('proxy')
    go('px:on'); ok('没有节点不让开', p.says('先添加订阅')); go('px:add'); p.fill('t', 'abc'); p.yes(); ok('认不出链接不给存', '未识别到链接' in p.page.locator('.sheet').inner_text()); p.no()
    go('px:add'); p.fill('t', 'ss://YWVzLTI1Ni1nY206cGFzcw@1.2.3.4:8388#香港1'); p.yes(); ok('存节点链接', p.until(lambda: posts('/proxy/add')) and p.until(lambda: '自定义节点' in p.text()), [posts('/proxy/add'), p.toast(), p.text()[:500]]); p.shot('proxy-sub')
    ok('没有模式了，有分流入口', not p.page.locator('[data-a^="px:mode"]').count() and p.has('[data-a="go:split"]'))
    # —— 每台设备
    go('tab:wifi', 'go:devices', 'go:device:' + MAC); ok('设备页有走哪里和限速', p.has(f'[data-a="go:egress:{MAC}"]') and p.has(f'[data-a="go:limit:{MAC}"]') and '跟随分流' in p.text(), p.text()[:600]); p.shot('device2')
    lan = lambda: json.load(p.url(LP, '/lan'))['devices']; direct = lambda: json.load(p.url(LP, '/proxy'))['direct']
    go('go:egress:' + MAC); ok('这台走哪里', p.until(lambda: '仅使用一张卡' in p.text() and '卡 3' in p.text())); p.shot('egress'); go('eg:sim:1'); ok('该设备仅使用卡 2', p.says('仅使用卡 2') and posts('/split/device')[-1] == {'mac': MAC, 'to': '4G1'} and p.until(lambda: any(d['mac'] == MAC and d['line'] == 1 for d in lan())), lan())
    go('eg:direct'); ok('这台照常：卡的设置去掉', p.says('使用默认出口') and p.until(lambda: direct() == [MAC] and not any(d['line'] >= 0 for d in lan())), [direct(), lan()])
    go('eg:def'); ok('改回跟着分流', p.says('跟随分流') and p.until(lambda: direct() == [] and not any(d['line'] >= 0 for d in lan())), [direct(), lan()])
    go('back', 'go:limit:' + MAC, 'lim:d:5'); ok('下载限速', p.until(lambda: posts('/lan/limit')[-1:] == [{'mac': MAC, 'down': 5, 'up': 0}]), posts('/lan/limit')); p.page.wait_for_timeout(600); go('lim:u:2'); ok('上传限速', p.until(lambda: posts('/lan/limit')[-1:] == [{'mac': MAC, 'down': 5, 'up': 2}]), posts('/lan/limit')); p.shot('limit')
    go('lim:d:0'); p.page.wait_for_timeout(500); go('lim:u:0'); ok('取消限速', p.until(lambda: posts('/lan/limit')[-1:] == [{'mac': MAC, 'down': 0, 'up': 0}]))
    # —— 信号优化
    p.dev(tune={"sig": {"78": [-92, 11.0], "41": [-97, 4.0], "28": [-78, 13.0], "1": [-88, 9.0]}, "all": "1,3,28,41,78,79", "bands": "1,3,28,41,78,79", "sets": [], "refuse": False})
    go('tab:net', 'go:mode'); ok('频段页有信号优化', p.has('[data-a="go:tune"]')); go('go:tune'); p.shot('tune'); go('tune'); p.yes(); ok('信号优化锁定最好的频段', p.says('已锁定 n78', 30000) and p.lnk()['tune']['locked'] == 78, [p.toast(), p.lnk()['tune']]); p.gone('.alert', 20000)
    ok('列出试过的频段', 'n78　最佳' in p.text() and '此处无服务' in p.text(), p.text()[:600]); p.shot('tune-done')
    go('untune'); ok('恢复全部频段', p.says('已恢复全部频段') and p.lnk()['tune']['locked'] == 0); p.gone('.alert', 20000)
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
