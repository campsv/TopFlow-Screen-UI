#!/usr/bin/env python3
"""App 里三张卡的网络选择和 APN，还有连着旧版设备的时候。   modnet_flows.py 目录 网页 LINKD"""
import sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:600], flush=True)
p = Phone(run, www, linkd)
try:
    p.login(); go = p.tap; sel = lambda i: p.lnk()['selects'][i]; apn = lambda c: json.load(p.url(LP, '/dev/apn?card=' + c)); idle = lambda: p.gone('.alert', 40000)
    go('go:sim') if p.page.locator('[data-a="tab:sim"]').count() else None
    p.page.evaluate("DO.go('nets')"); ok('网络选择有三张卡', p.has('[data-a="x:nsim:2"]')); go('x:nsim:1'); p.shot('nets-2'); go('netscan'); ok('说的是卡 2', '卡 2 将断开 1 至 3 分钟' in p.page.locator('.sheet').inner_text()); p.yes(); ok('卡 2 搜出网络', p.has('[data-a="net:1"]', 30000) and not sel(0)['list'], p.text()); idle(); p.shot('nets-2-list')
    go('net:1'); p.yes(); ok('卡 2 手动注册', p.says('已注册') and sel(1)['manual'] == 1 and sel(0)['manual'] != 1, p.toast()); idle(); p.shot('nets-2-picked'); go('net:auto'); ok('卡 2 恢复自动', p.says('已恢复自动选网') and sel(1)['manual'] == 0, p.toast()); idle()
    p.page.evaluate("DO.back();DO.go('apn')"); ok('卡 1 照旧', p.has('[data-a="apnadd"]') and not p.page.locator('[data-a^="apndel"]').count()); go('aslot:201'); ok('卡 2 的列表', p.has('[data-a="apndel:0"]'), p.text()); p.shot('apn-2')
    go('apnadd'); p.page.wait_for_timeout(300); p.shot('apn-2-add'); p.fill('n', '公司专网'); p.fill('a', 'corp.iot'); p.fill('p', 'S3cret'); p.yes(); ok('有密码没有用户名时提醒', '请填写用户名' in p.page.locator('.sheet .err').inner_text()); p.fill('u', 'joe'); p.page.locator('.sheet [data-o="2"]').tap(); p.yes()
    ok('带用户名和密码添加', p.until(lambda: [(x['name'], x['apn'], x['user'], x['has_pass'], x['auth']) for x in apn('4G1')['list']][1:] == [('公司专网', 'corp.iot', 'joe', True, 2)]), apn('4G1')); ok('卡 3 没有跟着变', len(apn('4G2')['list']) == 1); idle(); p.has('[data-a="apn:1"]')
    go('apn:1'); p.yes(); ok('启用', p.says('APN 已切换', 40000) and apn('4G1')['on'] == 'a2', [p.toast(), p.lnk()['job']]); idle(); p.shot('apn-2-on')
    go('apnedit:1'); p.fill('n', '专网'); p.yes(); ok('改名称，密码还在', p.until(lambda: apn('4G1')['list'][1]['name'] == '专网') and apn('4G1')['list'][1]['has_pass'], apn('4G1')); idle(); go('apndel:1'); ok('使用中的不能删', p.says('正在使用'))
    go('apnadd'); p.fill('a', 'wrong'); p.yes(); p.has('[data-a="apn:2"]'); idle(); go('apn:2'); p.yes(); ok('连不上时退回并说明', p.says('已恢复原 APN', 60000) and apn('4G1')['on'] == 'a2', p.toast()); idle(); go('apndel:2'); p.yes(); ok('删除', p.until(lambda: len(apn('4G1')['list']) == 2)); idle()
    go('apn:auto'); p.yes(); ok('换回自动', p.until(lambda: apn('4G1')['on'] == '', 40), apn('4G1')); idle()
    # 设备版本低于 7.25：/dev 没有 selects，也没有 /dev/apn
    p.page.evaluate("()=>{const a=ask;ask=async(...x)=>{if(x[2].startsWith('/dev/apn'))return {status:404,j:{}};const r=await a(...x);if(x[2]==='/dev'&&r.j)delete r.j.selects;return r}}"); p.page.evaluate("DO.back();DO.go('nets')"); p.page.evaluate('dev().then(()=>paint())'); ok('旧版设备只有卡 1 可以选网', p.gone('[data-a="x:nsim:1"]') is not False and '仅影响卡 1' in p.text(), p.text())
    p.page.evaluate("DO.back();X.apn={};DO.go('apn')"); ok('旧版设备的 APN 页照旧', p.has('[data-a="apnedit:0"]') and not p.page.locator('[data-a^="apndel"],[data-a="apnadd"]').count(), p.text())
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
