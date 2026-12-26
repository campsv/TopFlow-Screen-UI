#!/usr/bin/env python3
"""屏幕上三张卡的网络选择和蜂窝数据网络（APN）。   modnet_flows.py 目录 SIM [主题] [风格]"""
import json, sys, time
from simctl import Sim
R, B = sys.argv[1], sys.argv[2]; TH = int(sys.argv[3]) if len(sys.argv) > 3 else 0; LOOK = int(sys.argv[4]) if len(sys.argv) > 4 else 0; bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:500], flush=True)
s = Sim(R, binary=B, theme=TH)
try:
    has = lambda q, t=8: s.wait(lambda: s.rect(q), t); toast = lambda t, w=20: s.wait(lambda: t in s.state()['toast'], w)
    sel = lambda i: s.link('/dev')['selects'][i]; apn = lambda c: s.link('/dev/apn?card=' + c)
    def go(*a):
        for x in a: s.act(x)
    def settled(): s.wait(lambda: s.link('/dev')['job']['state'] != 'running', 40); time.sleep(1.2)
    s.unlock(); s.wait(lambda: s.link('/dev').get('selects'), 6)
    if LOOK: go('sub:settings.html', 'sub:screen.html', f'x:look:{LOOK}'); time.sleep(.8); s.wait(lambda: not s.state()['island'], 8); go('back', 'back')
    # —— 网络选择
    go('sub:settings.html', 'sub:mobile.html', 'sub:nets.html'); ok('网络选择有三张卡', has('a[href="act:x:netcard:2"]')); time.sleep(.4); s.shot('nets-1')
    go('x:netcard:1'); time.sleep(.3); s.shot('nets-2'); go('x:dv:scan'); ok('提示里是卡 2', '卡 2 将断开' in s.state()['toast'], s.state()['toast']); go('x:dv:scan'); time.sleep(.5); s.shot('nets-2-run')
    ok('卡 2 列出网络', has('a[href="act:x:pick:1"]', 20) and s.link('/dev')['job']['line'] == '4G1' and not sel(0)['list'], s.link('/dev')['job']); settled(); s.shot('nets-2-list')
    go('x:pick:1', 'x:pick:1'); ok('卡 2 手动注册', toast('已注册到所选网络') and sel(1)['manual'] == 1 and sel(0)['manual'] != 1, s.state()); settled(); s.shot('nets-2-picked')
    go('x:netcard:0'); time.sleep(.3); ok('卡 1 的列表仍是空的', not s.rect('a[href="act:x:pick:0"]')); go('back'); time.sleep(.5); s.shot('mobile')
    go('sub:nets.html'); time.sleep(.3); go('x:netcard:1'); ok('再进来列表还在', has('a[href="act:x:pick:1"]')); go('x:dv:auto'); ok('恢复自动', toast('已恢复自动选网') and sel(1)['manual'] == 0, s.state()); settled()
    m = s.dev()['mods']; m['2']['nosim'] = 1; s.dev(mods=m); go('x:netcard:2', 'x:dv:scan', 'x:dv:scan'); ok('卡 3 没插卡时说明', has('a[href="act:x:dv:dismiss"]')); s.shot('nets-3-bad'); go('x:dv:dismiss'); m['2']['nosim'] = 0; s.dev(mods=m)
    # —— APN
    go('back', 'sub:apn.html'); ok('卡 1 照旧', has('a[href="act:x:apnadd"]') and not s.rect('a[href="act:x:apndel"]')); time.sleep(.4); s.shot('apn-1')
    go('x:apnslot:201'); ok('卡 2 可以添加和删除', has('a[href="act:x:apndel"]')); time.sleep(.4); s.shot('apn-2'); go('x:apnadd'); time.sleep(.4); s.shot('apn-2-add')
    s.type('cmiot'); go('x:ok'); ok('卡 2 添加 APN', s.wait(lambda: [x['apn'] for x in apn('4G1')['list']] == ['cmnet', 'cmiot']), apn('4G1')); ok('卡 3 没有跟着变', len(apn('4G2')['list']) == 1)
    has('a[href="act:x:apnuse:1"]'); time.sleep(1); go('x:apnuse:1'); ok('启用要点两次', apn('4G1')['on'] == ''); go('x:apnuse:1'); time.sleep(.6); s.shot('apn-2-run'); ok('卡 2 启用', toast('卡 2 的 APN 已切换') and apn('4G1')['on'] == 'a2', s.state()); settled(); s.shot('apn-2-on')
    go('x:apndel'); time.sleep(.3); s.shot('apn-2-del'); go('x:apnrm:1'); ok('使用中的不能删', '正在使用' in s.state()['toast'], s.state()['toast']); go('x:apnrm:0'); ok('删除要点两次', len(apn('4G1')['list']) == 2); go('x:apnrm:0'); ok('删除', s.wait(lambda: [x['id'] for x in apn('4G1')['list']] == ['a2']), apn('4G1')); time.sleep(1); go('x:apndel')
    s.link('/dev/apn/save', {'card': '4G1', 'apn': 'wrong', 'name': '连不上的'}); go('back', 'sub:apn.html'); ok('进来时还停在卡 2', has('a[href="act:x:apnuse:1"]')); go('x:apnuse:1', 'x:apnuse:1'); ok('连不上时说明并退回', has('a[href="act:x:dv:dismiss"]', 40) and apn('4G1')['on'] == 'a2', s.link('/dev')['job']); time.sleep(1); s.shot('apn-2-bad'); go('x:dv:dismiss')
    go('x:apnauto', 'x:apnauto'); ok('换回自动', s.wait(lambda: apn('4G1')['on'] == '', 20)); settled(); go('x:apnslot:101'); time.sleep(1); s.shot('apn-3')
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(R + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
