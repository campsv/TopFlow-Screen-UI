"""App 2.5: 上网时间、广告拦截、分流、备份与恢复、流量月报.   app4_flows.py RUNDIR WWW LINKD"""
import json, os, sys, time; sys.path.insert(0, __file__.rsplit('/', 1)[0])
os.environ['TZ'] = 'XXX%+d' % -((12 - time.gmtime().tm_hour) % 24); time.tzset()     # midday here
os.environ['LINK_BLOCK_ADS'] = os.environ['LINK_BLOCK_BAD'] = 'file:///nonexistent'
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd)
def go(*a):
    for x in a: p.tap(x)
care = lambda: json.load(p.url(LP, '/care'))
MAC = '32:03:f1:e9:5c:ab'
rule = lambda: [d for d in care()['devices'] if d['mac'] == MAC][0]
try:
    [open(run + f'/card/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    p.dev(clients=[{"mac": MAC, "name": "Secret", "ip": "192.168.0.101"}, {"mac": "aa:bb:cc:00:11:22", "name": "Guest-Phone", "ip": "192.168.0.50"}]); time.sleep(2)
    p.login(); p.page.wait_for_timeout(1000)
    go('tab:more'); ok('设置里有四个新入口', all(p.has(f'[data-a="go:{k}"]') for k in ('care', 'block', 'split', 'backup')))
    go('go:care'); ok('上网时间：列出设备', p.until(lambda: 'Secret' in p.text() and 'Guest-Phone' in p.text()), p.text()[:400]); p.shot('care')
    go('go:cared:' + MAC); ok('设备页', p.until(lambda: '时间安排' in p.text() and '每天上网时长' in p.text()), p.text()[:400])
    go('cwon:0'); ok('打开断网时段：默认 22 点到 7 点', p.says('每天 22:00 至 07:00 断网') and rule()['win'][0] == {'on': True, 'days': 127, 'from': 1320, 'to': 420}, rule())
    go('cwtime:0'); ok('改时间用时间框', p.has('.sheet input[type=time]')); p.fill('f', '21:30'); p.fill('t', '06:45'); p.yes()
    ok('时间改好', p.says('已改为 21:30 至 06:45') and rule()['win'][0]['from'] == 1290 and rule()['win'][0]['to'] == 405, rule())
    go('cwset:0:79'); ok('上学日前一晚', p.says('上学日前一晚') and rule()['win'][0]['days'] == 79)
    go('cwday:0:4'); ok('按星期单独点', p.until(lambda: rule()['win'][0]['days'] == 79 | 16), rule())
    go('cwon:1'); ok('第二段', p.until(lambda: rule()['win'][1]['on']), rule()); go('cwon:1'); p.until(lambda: not rule()['win'][1]['on'])
    go('cquota:120'); ok('每天 2 小时', p.says('每天上网时长 2 小时') and rule()['quota'] == 120)
    go('cquota:x'); p.fill('m', '75'); p.yes(); ok('自定义 75 分钟', p.says('每天上网时长 1 小时 15 分') and rule()['quota'] == 75)
    p.shot('cared')
    go('cpause:60'); ok('暂停 1 小时', p.says('暂停 1 小时') and rule()['off'] and p.until(lambda: '断网中' in p.text()), rule())
    ok('断网时给放行按钮', p.has('[data-a="cpass:60"]')); p.shot('cared-off')
    go('cpass:0'); ok('取消暂停', p.says('恢复规则') and not rule()['off'])
    go('cbonus:30'); ok('今天多 30 分钟', p.says('今天延长 30 分钟') and rule()['bonus'] == 30)
    go('back', 'back', 'go:block'); ok('拦截页', p.until(lambda: '拦截广告和恶意网站' in p.text()))
    go('blk:on'); ok('打开拦截', p.says('拦截已打开') and care()['block']['on']); ok('开关和设备列表', p.until(lambda: '适用设备' in p.text() and 'Guest-Phone' in p.text())); p.shot('block')
    go('blkdev:' + MAC); ok('单独关一台', p.says('该设备已停止拦截') and rule()['noblock'])
    go('blkmode:1'); ok('改成只拦打开的', p.says('仅拦截已打开的设备') and care()['block']['mode'] == 1 and not rule()['noblock'])
    go('blk:ads'); ok('关掉广告这一类', p.says('已保存') and not care()['block']['ads'])
    go('blk:on'); ok('关拦截先问', p.has('.sheet')); p.yes(); ok('已关闭', p.says('拦截已关闭') and not care()['block']['on'])
    sp = lambda: json.load(p.url(LP, '/split'))
    go('back', 'go:split'); ok('分流页：三种分法', p.until(lambda: all(t in p.text() for t in ('不分流', '按目的地', '均衡', '选择设备'))), p.text()[:300]); p.shot('split-none')
    go('spmode:share'); ok('多卡均衡', p.says('多卡均衡') and sp()['mode'] == 'share' and json.load(p.url(LP, '/lan'))['balance']['mode'] == 1, sp()['mode']); ok('能选按连接还是按设备', p.has('[data-a="spby:2"]')); p.shot('split-share')
    go('spby:2'); ok('改成按设备', p.says('按设备分') and json.load(p.url(LP, '/lan'))['balance']['mode'] == 2)
    go('spmode:none'); ok('不分流', p.says('分流已关闭') and sp()['mode'] == 'none' and json.load(p.url(LP, '/lan'))['balance']['mode'] == 0)
    go('spmode:kind'); ok('按去向：这里没有 mihomo，会说明', p.says('mihomo') and sp()['mode'] == 'none' and sp()['made'], sp()['error'])
    go('back', 'go:data', 'go:usage', 'uline:all'); ok('月报', p.until(lambda: '月合计' in p.text() and '各卡用量' in p.text()), p.text()[:400]); p.shot('stmo')
    go('back', 'back', 'go:backup'); ok('备份页', p.until(lambda: '备份到手机' in p.text()))
    go('bksave'); ok('备份到手机', p.says('已备份到手机') and len(json.loads(p.saved['backups'])) == 1 and 'care.json' in json.loads(p.saved['backups'])[0]['data']['files'], list(p.saved))
    go('bkshare:0'); ok('导出备份文件', p.until(lambda: any(n == 'share' and a['name'].endswith('.json') for n, a in p.asked)))
    go('snap'); ok('设备上存一份', p.says('设备备份已保存') and any(not b['auto'] for b in care()['backups']))
    p.shot('backup')
    json.load(p.url(LP, '/care/time', json.dumps({'mac': MAC, 'quota': 0}).encode()))
    import threading
    def again():                        # the screen's program starts the service again on the device
        old = [x for x in p.procs if x.args == [linkd]][0]; old.wait(30)
        p.procs.append(subprocess.Popen([linkd], env=dict(os.environ, LINK_PORT=str(LP), LINK_DATAD=str(CP), LINK_QMI_DIR=run + '/card', LINK_DIR=run + '/card', LINK_QUICK='4', LINK_HOME=run, LINK_MWAN3=run + '/mwan3')))
    threading.Thread(target=again, daemon=True).start()
    go('bkload:0'); ok('恢复先问', p.has('.sheet')); p.yes(); seen = []
    for _ in range(120):
        t = p.toast(); seen.append(t) if not seen or seen[-1] != t else None
        if '恢复完成' in t: break
        p.page.wait_for_timeout(500)
    ok('从手机恢复，等服务回来', '恢复完成' in seen[-1], seen)
    def q75():
        try: return rule()['quota'] == 75
        except OSError: return False
    ok('恢复后设置回来了', p.until(q75, 20))
    # 分流在运行时的样子：真的要有 mihomo，这里换掉设备的回答
    K = lambda i, n, to='', **k: {'id': i, 'name': n, 'main': i in ('intl', 'ai', 'cn'), 'to': to, 'text': '', 'group': '', 'stop': False, 'hits': 0, 'then': [], 'waiting': False, 'now': to, **k}
    base = json.load(p.url(LP, '/split'))
    p.over['/split'] = {**base, 'mode': 'kind', 'state': 'on', 'made': True, 'error': '', 'job': {'kind': '', 'step': '', 'error': ''}, 'nodes': True, 'proxy_on': True, 'cards': [{'id': '5G', 'up': True}, {'id': '4G1', 'up': False}, {'id': '4G2', 'up': True}], 'devices': [{'mac': MAC, 'to': '4G2', 'waiting': False}], 'rules': 6, 'hits': 120,
        'kinds': [K('intl', '国外', '5G', then=['proxy', '4G2', 'DIRECT']), K('ai', 'AI', '4G1', stop=True, waiting=True, now='block'), K('cn', '国内', '4G2', then=['DIRECT']), K('game', '游戏'), K('video', '海外视频', '4G1', waiting=True, now=''), K('bank', '网银支付', 'block')]}
    go('back'); p.page.wait_for_timeout(500); go('tab:more', 'go:split'); ok('三类各走哪里，断了怎么办', p.until(lambda: all(t in p.text() for t in ('国外', '断线时切换至代理节点，其次卡 3，其次默认', 'SIM 卡未连接，暂时停用', '2 类', '规则与策略组', '120 次'))), p.text()[:600]); p.shot('split-kind')
    go('go:splitk'); ok('按应用分流', p.until(lambda: '游戏' in p.text() and 'SIM 卡未连接，暂时跟随国内和国外' in p.text() and '停用' in p.text())); p.shot('split-kinds'); go('back')
    go('go:splitto:intl'); ok('国外能选卡和节点，没有“停用”', p.has('[data-a="spto:intl:4G2"]') and p.has('[data-a="spto:intl:proxy"]') and not p.has('[data-a="spto:intl:block"]', 500)); go('back')
    go('go:splitto:ai'); ok('AI：断线就停用的说明', p.until(lambda: '跟随国外' in p.text() and '不切换出口' in p.text() and '当前未连接' in p.text()) and p.has('[data-a="spto:ai:block"]')); p.shot('split-to')
    p.sent.clear(); go('spto:ai:4G2'); ok('选了走卡 3，回到分流页', p.until(lambda: ['/split/to', {'id': 'ai', 'to': '4G2'}] in p.sent) and p.has('[data-a="spmode:kind"]'), p.sent)
    p.over['/split'].update(can_all=True, all=True, over='global'); ok('临时全部走节点时说得清楚', p.has('[data-a="spall"][aria-checked="true"]', 15000) and '以下设置暂停生效' in p.text()); p.shot('split-over'); c = len(p.sent); go('spall'); ok('一按就改回来', p.until(lambda: ('/split/all', {'on': False}) in [tuple(x) for x in p.sent[c:]]), p.sent[c:]); p.over.pop('/split')
    p.page.wait_for_timeout(7000); go('go:splitdev'); ok('选择设备', p.until(lambda: 'MacBook-Pro' in p.text() and '跟随分流' in p.text()), p.text()[:300]); p.shot('split-dev')
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
