"""分流的高级部分, like Shadowrocket: rules, groups, lists, import and export.   app5_flows.py RUNDIR WWW LINKD
Without mihomo here: the rules are made and edited while it does not run, which is how they are set up before switching on."""
import json, os, sys, time; sys.path.insert(0, __file__.rsplit('/', 1)[0])
os.environ['LINK_BLOCK_ADS'] = os.environ['LINK_BLOCK_BAD'] = 'file:///nonexistent'
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd)
def go(*a):
    for x in a: p.tap(x)
rp = lambda: json.load(p.url(LP, '/proxy/rp'))
MAC = 'a4:83:e7:11:22:33'
try:
    p.dev(clients=[{"mac": MAC, "name": "Secret", "ip": "192.168.0.101"}]); time.sleep(2)
    p.login(); p.page.wait_for_timeout(1000)
    import urllib.error
    for k, v in (('intl', '5G'), ('cn', '4G1'), ('ai', '4G2')):
        for _ in range(60):
            try: p.url(LP, '/split/to', json.dumps({'id': k, 'to': v}).encode()); break
            except urllib.error.HTTPError as e:
                if e.code != 409: raise
                time.sleep(.5)
    p.until(lambda: not json.load(p.url(LP, '/proxy')).get('job', {}).get('kind'), 60)
    go('tab:more'); ok('设置里只有一个“分流”', p.has('[data-a="go:split"]') and not p.has('[data-a="go:rp"]', 500))
    go('go:split'); ok('规则已经有了，能进高级', p.has('[data-a="go:rp"]')); go('go:rp'); ok('没按去向分时说明不起作用', p.until(lambda: '规则不生效' in p.text()), p.text()[:300])
    ok('生成了国外、国内、AI 三个策略组', p.until(lambda: all(n in p.text() for n in ('国内', '国外', 'AI'))) and [g['use'] for g in rp()['groups']] == [['5G', '4G1', 'DIRECT'], ['4G1', 'DIRECT'], ['4G2']], rp()['groups'])
    p.shot('rp')
    go('go:rules'); ok('规则列表', p.until(lambda: '规则集：海外 AI' in p.text() and '其余流量' in p.text()), p.text()[:400]); p.shot('rules')
    go('rpradd'); ok('添加规则页', p.until(lambda: '添加规则' in p.text() and '网址后缀' in p.text()))
    go('rpval'); p.fill('v', 'google.com'); p.yes()
    go('go:rppick:to'); ok('去处里有卡、照常、拒绝和策略组', p.until(lambda: all(t in p.text() for t in ('卡 1', '卡 3', '默认', '拒绝', 'AI'))), p.text()[:300])
    go('rpset:to:4G1'); ok('选好回到规则', p.until(lambda: '卡 2' in p.text() and 'google.com' in p.text())); p.shot('rpr')
    go('rpsave'); ok('保存：放在兜底前面', p.says('已保存') and rp()['rules'][-2]['value'] == 'google.com' and rp()['rules'][-2]['to'] == '4G1', [p.toast(), rp()['job'], rp()['rules']])
    n = len(rp()['rules']) - 2
    go('go:rpr:%d' % n, 'rpoff'); ok('停用', p.says('已停用') and rp()['rules'][n]['off'])
    go('rpmv:-1'); ok('上移', p.says('已移动') and rp()['rules'][n - 1]['value'] == 'google.com')
    go('go:rpr:%d' % (n - 1), 'rpdel'); p.yes(); ok('删除', p.says('已删除') and all(r['value'] != 'google.com' for r in rp()['rules']))
    go('rpradd', 'go:rppick:type'); ok('条件类型列表', p.until(lambda: '局域网设备' in p.text() and 'IP 所在国家' in p.text() and '规则集' in p.text()))
    go('rpset:type:DEVICE', 'rpval'); ok('设备从连着的设备里选', p.until(lambda: 'MacBook-Pro' in p.text()), p.text()[:300])
    go('rpset:value:' + MAC, 'go:rppick:to', 'rpset:to:4G2', 'rpsave'); ok('按设备的规则', p.says('已保存') and any(r['type'] == 'DEVICE' and r['value'] == MAC for r in rp()['rules']), rp()['rules'])
    go('back'); go('rpgnew'); ok('新建策略组页', p.until(lambda: '选择方式' in p.text() and '故障切换' in p.text()))
    go('rpgname'); p.fill('n', '游戏'); p.yes(); go('rpgt:fallback', 'rpgm:4G2', 'rpgm:5G', 'rpgstop'); p.shot('rpg')
    ok('成员按点选顺序', '第 1 个' in p.text() and '第 2 个' in p.text())
    go('rpgsave'); ok('保存策略组', p.says('已保存') and [g for g in rp()['groups'] if g['name'] == '游戏'] == [{**[g for g in rp()['groups'] if g['name'] == '游戏'][0], 'type': 'fallback', 'use': ['4G2', '5G'], 'stop': True}], rp()['groups'])
    go('go:rpg:游戏', 'rpgdel'); p.yes(); ok('删掉策略组', p.says('已删除') and all(g['name'] != '游戏' for g in rp()['groups']))
    go('go:rpsets'); ok('规则集页：内置的列出来', p.until(lambda: '国内名单' in p.text() and '海外视频' in p.text()))
    go('rpsetadd'); p.fill('n', '我的名单'); p.fill('u', 'https://example.org/my.list'); p.yes(); ok('加规则集，格式自己认', p.says('已添加') and rp()['sets'][0]['behavior'] == 'classical', rp()['sets'])
    go('back'); ok('节点出站只在代理页', not p.has('[data-a="go:rpvia"]', 500)); go('tab:more', 'go:proxy'); ok('代理页有节点出站', p.has('[data-a="go:pxout"]')); p.shot('proxy')
    go('go:pxout'); ok('默认写着现在走哪张卡', p.has('[data-a="pxout:4G2"]') and not p.has('[data-a="pxalt:5G"]', 500) and ('当前为' in p.text() or '当前未连接' in p.text()), p.text()[:300]); p.shot('pxout')
    go('pxout:4G2'); ok('选卡 3', p.says('节点出站已改为卡 3') and rp()['via'] == ['4G2'], [p.toast(), rp()['via']]); ok('能选备选', p.has('[data-a="pxalt:5G"]') and not p.has('[data-a="pxalt:4G2"]', 500))
    go('pxalt:5G'); ok('备选卡 1', p.until(lambda: rp()['via'] == ['4G2', '5G'])); p.page.wait_for_timeout(600); p.shot('pxout3'); go('pxout:5G'); ok('换成卡 1，备选去掉重复的', p.until(lambda: rp()['via'] == ['5G'])); go('pxout:'); ok('恢复默认', p.until(lambda: rp()['via'] == [])); go('tab:more', 'go:split', 'go:rp')
    go('go:rpio', 'rpimp:text')
    p.fill('t', '[Rule]\nDOMAIN-SUFFIX,bilibili.com,REJECT\nUSER-AGENT,x*,DIRECT\nGEOIP,CN,国内组\nFINAL,DIRECT\n[Proxy Group]\n国内组 = select,4G1,DIRECT\n'); p.yes()
    ok('导入先给看结果', p.until(lambda: p.page.locator('.sheet').count() and '3 条规则、1 个策略组' in p.page.locator('.sheet').inner_text() and 'USER-AGENT' in p.page.locator('.sheet').inner_text()), p.page.locator('.sheet').inner_text() if p.page.locator('.sheet').count() else '')
    p.shot('rpimport'); p.yes(); ok('导入', p.says('已导入') and [r['type'] for r in rp()['rules']] == ['DOMAIN-SUFFIX', 'GEOIP', 'FINAL'], rp()['rules'])
    go('rpexp'); ok('导出成文件', p.until(lambda: any(n == 'share' and a['name'] == 'topflow-rules.conf' and '[Rule]' in a['text'] for n, a in p.asked)))
    go('back', 'go:rpconns'); ok('连接记录：没在运行时说明', p.until(lambda: '当前未按目的地分流' in p.text()))
    go('back', 'go:rptest', 'rptest'); p.fill('u', 'chatgpt.com'); p.yes(); ok('网址测试：没在运行时说明', p.says('请先打开按目的地分流'))
    # 严格模式；设备和 App 的版本
    sp = lambda: json.load(p.url(LP, '/split')); post = lambda path, o: p.url(LP, path, json.dumps(o).encode()); go('tab:more', 'go:split'); ok('没有指定卡时没有严格模式', p.has('[data-a="go:splitdev"]') and not p.has('[data-a=spstrict]', 500))
    post('/split/device', {'mac': MAC, 'to': '4G2'}); p.until(lambda: not sp()['job']['kind']); go('tab:home', 'tab:more', 'go:split'); go('spstrict'); ok('打开严格模式', p.says('严格模式已打开') and sp()['strict'], [p.toast(), sp()['strict']]); p.shot('strict')
    s_ = sp(); s_.update(mode='kind', cut=True); p.over['/split'] = s_; ok('断网时页面写明', p.until(lambda: '分流未运行，已断网' in p.text(), 12), p.text()[:300]); del p.over['/split']; p.page.wait_for_timeout(6500); go('spstrict'); ok('关闭', p.says('严格模式已关闭') and not sp()['strict']); post('/split/device', {'mac': MAC, 'to': ''})
    go('tab:home'); ok('版本配套：首页不提示', p.until(lambda: '网速' in p.text() and '本期' in p.text()) and '较旧' not in p.text() and '可更新' not in p.text(), p.text()[:200]); go('tab:more', 'go:about'); ok('关于本机写着两边的版本', p.until(lambda: 'TopFlow 版本' in p.text() and p.page.evaluate('BUILT_FOR') in p.text()) and '可更新' not in p.text(), p.text())
    p.over['/version'] = {'ok': True, 'version': '2.21'}; go('back', 'go:about'); ok('设备版本旧：写着怎么更新', p.until(lambda: '7.21' in p.text() and '可更新至' in p.text() and '软件更新' in p.text()), p.text()); go('tab:home'); ok('首页也提示', p.until(lambda: '设备版本 7.21 较旧' in p.text()), p.text()[:300])
    p.over['/version'] = {'ok': True, 'version': '9.1', 'device': '9.1', 'app': '9.2'}; go('tab:more', 'go:about'); ok('App 旧：提示新版本', p.until(lambda: '可更新至 9.2' in p.text() and '较旧' not in p.text()), p.text()); del p.over['/version']
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
