#!/usr/bin/env python3
"""屏幕上三张卡的短信：列出、按卡看、打开就算读过、删、回、用哪张卡发，读不到和快存满的提示。   sms_flows.py 目录 SIM [主题] [风格]"""
import json, sys, time
from simctl import Sim
R, B = sys.argv[1], sys.argv[2]; TH = int(sys.argv[3]) if len(sys.argv) > 3 else 0; LOOK = int(sys.argv[4]) if len(sys.argv) > 4 else 0; bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:400], flush=True)
u16 = lambda t: t.encode('utf-16-be').hex().upper()
row = lambda i, num, text, date, tag=1: {"id": str(i), "number": num, "content": u16(text), "tag": str(tag), "date": date}
s = Sim(R, binary=B, theme=TH)
try:
    mods = lambda: s.dev()['mods']; has = lambda q, t=5: s.wait(lambda: s.rect(q), t); page = lambda p: s.wait(lambda: s.state()['page'] == p, 4)
    def mod(n, **k): m = mods(); m[n].update(k); s.dev(mods=m)
    def go(*a):
        for x in a: s.act(x)
    m = s.test({})['state']['modems']; m[1]['net'].update(operator='CMCC', plmn='46000'); m[2]['net'].update(operator='CHN-CT', plmn='46011'); [x['sim'].update(imsi=q + '0000000001') for x, q in zip(m, ('46001', '46000', '46011'))]; s.test({'state': {'modems': m, 'net': {'mcc': 460, 'mnc': 1}}})
    U2 = 10**10; U3 = 2 * 10**10
    s.unlock(); s.wait(lambda: s.link('/sms/state').get('cards'), 6)
    if LOOK: go('sub:settings.html', 'sub:screen.html', f'x:look:{LOOK}'); time.sleep(.8); s.wait(lambda: not s.state()['island'], 8); go('back', 'back')
    mod('2', msgs=[row(5, '+8613800138000', '晚上几点到家？', '26,12,17,12,02,00,+32'), row(6, '10000', '【中国电信】您本期流量已用 12.4GB，剩余 87.6GB。', '26,12,15,08,30,00,+32', 0), row(7, '10000', '1', '26,12,15,08,29,00,+32', 2), row(8, '95588', '2', '26,12,14,08,29,00,+32', 3)])
    time.sleep(2.2); go('sub:sms.html'); ok('三张卡的都列出来', has(f'a[href="act:sms:{U2 + 1}"]') and has(f'a[href="act:sms:{U3 + 5}"]') and has('a[href="act:sms:53"]'), s.state()); time.sleep(.5); s.shot('sms-all')
    s.cmd('swipe 160 420 160 120 260'); time.sleep(.6); s.shot('sms-all2'); s.cmd('swipe 160 120 160 420 260'); time.sleep(.6)
    go('x:smscard:1'); ok('只看卡 2', has(f'a[href="act:sms:{U2 + 1}"]') and not s.rect('a[href="act:sms:53"]')); s.shot('sms-card2')
    go('x:smscard:2'); ok('只看卡 3', has(f'a[href="act:sms:{U3 + 5}"]') and not s.rect(f'a[href="act:sms:{U2 + 1}"]')); s.shot('sms-card3')
    go(f'sms:{U3 + 5}'); time.sleep(.3); s.shot('sms-open3'); ok('打开就算读过', s.wait(lambda: next(m for m in mods()['2']['msgs'] if m['id'] == '5')['tag'] == '0', 6), mods()['2'])
    go('smsask'); ok('回复：号码、卡都填好', page('ask.html') and has('a[href="act:x:smsvia:2"]') and not s.rect('a[href="act:x:cmd:0"]')); time.sleep(.3); s.shot('sms-reply')
    go('x:edit:text', 'x:clr'); s.type('8 dian'); go('x:ok'); page('ask.html'); time.sleep(.3); go('x:send'); s.shot('sms-arm'); ok('要点两次', not mods()['2'].get('sent')); go('x:send')
    ok('用卡 3 发出去', s.wait(lambda: (mods()['2'].get('sent') or [{}])[-1].get('to') == '+8613800138000', 12), mods()['2'].get('sent')); s.wait(lambda: not s.state()['island'], 9)
    go('back'); ok('回到短信', page('sms.html')); ok('还停在刚才那张卡，发出的也在', has(f'a[href="act:sms:{U3 + 9}"]', 8) and not s.rect('a[href="act:sms:53"]')); time.sleep(.4); s.shot('sms-sent')
    go(f'sms:{U3 + 6}'); s.shot('sms-oper'); go('smsdel'); ok('删除要点两次', len(mods()['2']['msgs']) == 5); go('smsdel'); ok('从模块里删掉', s.wait(lambda: '6' not in [m['id'] for m in mods()['2']['msgs']], 8) and s.wait(lambda: not s.rect(f'a[href="act:sms:{U3 + 6}"]'), 8), mods()['2'])
    def shows(t, w=8):
        def f(): s.cmd(f'html {R}/out/_n.html'); time.sleep(.1); return t in open(R + '/out/_n.html').read()
        return s.wait(f, w)
    ok('右上角的条数是这张卡的', shows('共 4 条')); s.wait(lambda: not s.state()['island'], 9)
    mod('2', svc='gone'); go(f'sms:{U3 + 7}', 'smsdel', 'smsdel'); ok('模块的短信服务启动不了：直说', s.wait(lambda: '短信服务未运行' in s.state()['island'], 12), s.state()['island']); s.shot('sms-idle'); ok('页面上也写着，短信还在', shows('卡 3 的短信服务未运行，无法接收新短信') and has(f'a[href="act:sms:{U3 + 7}"]')); s.wait(lambda: not s.state()['island'], 9); s.shot('sms-idle2')
    mod('2', svc='idle'); go(f'sms:{U3 + 7}', 'smsdel', 'smsdel'); ok('能启动时：启动后删掉', s.wait(lambda: '7' not in [m['id'] for m in mods()['2']['msgs']], 15), mods()['2']); ok('提示去掉', s.wait(lambda: s.link('/sms/state')['cards'][2]['ok'], 8)); s.wait(lambda: not s.state()['island'], 9)
    mod('2', end='2'); go('x:smscard:1', f'sms:{U2 + 1}', 'smsask'); ok('运营商的短信：去查流量', page('ask.html') and has('a[href="act:x:cmd:0"]')); time.sleep(.3); s.shot('ask-card2'); go('x:smsvia:2'); time.sleep(.4); ok('换卡就换指令', has('a[href="act:x:cmd:0"]')); s.shot('ask-card3'); go('x:cmd:0', 'x:send', 'x:send')
    ok('没发出去就直说', s.wait(lambda: '发送失败' in s.state()['island'], 15), s.state()['island']); s.shot('ask-fail'); s.wait(lambda: not s.state()['island'], 9); go('x:smsvia:0', 'x:cmd:0', 'x:send', 'x:send'); ok('卡 1 还是走原来的路', s.wait(lambda: s.calls('sms.send_raw'), 5)); go('back')
    # 清空：点两次，只清选中的卡；看着它做；没删掉的写在页面上
    many = lambda a, b: [row(i, '10086', '第 %d 条' % i, '26,12,17,%02d,%02d,00,+32' % (i // 60, i % 60), 0) for i in range(a, b)]; left = lambda n: len(mods()[n]['msgs']); clr = 'a[href="act:x:smsclr"]'
    go('x:smscard:1'); mod('1', msgs=many(1, 101)); mod('2', msgs=many(1, 31)); ok('写着卡 2 有多少条', shows('卡 2 · 100 条', 12) and has(clr)); time.sleep(.3); s.shot('clear-row')
    go('x:smsclr'); ok('先说明要删什么，不马上删', s.wait(lambda: '将删除卡 2 的 100 条短信' in s.state()['island'], 3) and shows('再次轻点确认', 2) and left('1') == 100, s.state()['island']); time.sleep(.4); s.shot('clear-arm'); time.sleep(4); ok('过一会儿就不算了', shows('卡 2 · 100 条', 3) and left('1') == 100)
    go('x:smsclr'); mod('1', msgs=many(1, 101) + [row(101, '95588', '验证码 1234', '26,12,17,23,00,00,+32')]); go('x:smsclr'); ok('页面上看得到进度', shows('正在清空卡 2，已删除', 8)); s.shot('clear-run'); ok('说删了多少条', s.wait(lambda: '已删除 100 条短信' in s.state()['island'], 30), s.state()['island']); s.shot('clear-done'); ok('之后才到的留着，卡 3 没动', left('1') == 1 and left('2') == 30, (left('1'), left('2'))); s.wait(lambda: not s.state()['island'], 9)
    go('x:smscard:-1'); mod('2', wears=1); ok('全部的条数', shows('全部 · ', 5)); go('x:smsclr', 'x:smsclr'); ok('没删掉的，写明哪张卡剩多少、为什么', shows('卡 3 剩余 10 条：模块删除失败。', 60) and left('1') == 0 and left('2') == 10, mods()['2']); time.sleep(.4); s.shot('clear-part'); m = mods(); m['2'].pop('wears'); s.dev(mods=m); s.wait(lambda: not s.state()['island'], 9)
    go('back'); go('sub:sms.html'); time.sleep(1); ok('再打开就不写了', not shows('模块删除失败', 1)); go('x:smscard:1'); ok('没有短信时没有这一行', s.wait(lambda: not s.rect(clr), 6)); s.shot('clear-none')
    mod('1', down=1); mod('2', msgs=[row(i, '10000', '第 %d 条' % i, '26,12,%02d,09,00,00,+32' % (i % 17 + 1), 0) for i in range(1, 98)]); go('x:smscard:-1'); time.sleep(5.5)
    for _ in range(12): s.cmd('swipe 160 430 160 60 160'); time.sleep(.25)
    time.sleep(.8); s.shot('sms-notes'); go('back'); time.sleep(.5); s.shot('home')
    ok('程序还在', s.p.poll() is None)
finally: s.close()
print('失败 %d 项' % bad); sys.exit(bool(bad))
