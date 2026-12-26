"""App 2.10: 三张卡的短信。   app7_flows.py RUNDIR WWW LINKD [主题 风格]"""
import json, sys, time; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
u16 = lambda t: t.encode('utf-16-be').hex().upper()
row = lambda i, num, text, date, tag=1: {"id": str(i), "number": num, "content": u16(text), "tag": str(tag), "date": date}
p = Phone(run, www, linkd, saved={'theme': sys.argv[4], 'look': sys.argv[5]} if len(sys.argv) > 5 else None)
def go(*a):
    for x in a: p.tap(x)
mods = lambda: p.dev()['mods']
def mod(n, **k): m = mods(); m[n].update(k); p.dev(mods=m)
last = lambda path: next((b for u, b in reversed(p.sent) if u == path), None)
try:
    s = p.test({})['state']['modems']; s[1]['net'].update(operator='CMCC', plmn='46000'); s[2]['net'].update(operator='CHN-CT', plmn='46011'); [x['sim'].update(imsi=q + '0000000001') for x, q in zip(s, ('46001', '46000', '46011'))]; p.test({'state': {'modems': s, 'net': {'mcc': 460, 'mnc': 1, 'operator': 'China Unicom'}}})
    p.login(); p.page.wait_for_timeout(1200); ok('底栏的未读把三张卡都算上', p.until(lambda: p.page.locator('#tabs em').text_content(timeout=2000) == '2'), p.page.locator('#tabs').text_content())
    mod('2', msgs=[row(5, '+8613800138000', '晚上几点到家？', '26,12,17,12,02,00,+32'), row(6, '10000', '【中国电信】您本期流量已用 12.4GB，剩余 87.6GB。', '26,12,15,08,30,00,+32', 0), row(7, '10000', '1', '26,12,15,08,29,00,+32', 2), row(8, '95588', '2', '26,12,14,08,29,00,+32', 3), row(9, 'Telegram', '验证码 48213', '26,12,13,08,29,00,+32', 0)])
    p.page.wait_for_timeout(1500); go('tab:more', 'go:sms'); ok('三张卡的都在一起', p.has('[data-a="go:sms1:4G2.5"]') and p.has('[data-a="go:sms1:4G1.1"]') and p.has('[data-a="go:sms1:53"]')); ok('新的在前', p.page.locator('.msg').first.get_attribute('data-a') == 'go:sms1:4G2.5'); p.page.wait_for_timeout(300); p.shot('sms-all')
    go('smsv:1'); ok('只看卡 2', p.has('[data-a="go:sms1:4G1.1"]') and p.gone('[data-a="go:sms1:53"]')); go('smsv:2'); ok('只看卡 3', p.gone('[data-a="go:sms1:4G1.1"]') and '发送失败 95588' in p.text() and '发送至 10000' in p.text()); p.shot('sms-card3')
    go('go:sms1:4G2.5'); p.page.wait_for_timeout(300); p.shot('sms-one'); ok('打开就算读过', p.until(lambda: next(m for m in mods()['2']['msgs'] if m['id'] == '5')['tag'] == '0'))
    go('reply'); p.page.wait_for_timeout(200); p.shot('sms-reply'); ok('回复时已经选好卡 3', p.page.locator('.sheet .on').text_content() == '卡 3'); p.fill('t', '八点 😀'); p.yes(); ok('用卡 3 发出去', p.until(lambda: (mods()['2'].get('sent') or [{}])[-1] == {**(mods()['2'].get('sent') or [{}])[-1], 'to': '+8613800138000', 'text': '八点 😀'}) and p.says('已发送'), mods()['2'].get('sent')); p.gone('.alert')
    go('back'); ok('发出的在列表里', p.has('[data-a="go:sms1:4G2.10"]')); go('go:sms1:4G2.9'); ok('不是号码的无法回', not p.page.locator('[data-a="reply"]').count()); go('delsms'); p.yes(); ok('从模块里删掉', p.until(lambda: '9' not in [m['id'] for m in mods()['2']['msgs']]) and p.gone('[data-a="go:sms1:4G2.9"]')); p.gone('.alert')
    go('go:query'); ok('查流量跟着刚才那张卡', p.page.locator('.seg .on').text_content() == '卡 3' and '10001' in p.text()); go('smsw:1'); ok('换卡就换指令', p.until(lambda: 'CXSJLL' in p.text())); p.page.wait_for_timeout(200); p.shot('query'); mod('1', end='2'); go('cmd:0'); p.yes(); ok('没发出去就直说', p.says('发送失败', 20000), p.toast()); p.gone('.alert'); m = mods(); m['1'].pop('end'); p.dev(mods=m)
    go('compose'); p.page.wait_for_timeout(150); p.page.locator('.sheet [data-o="0"]').tap(); p.shot('compose'); p.fill('n', '10010'); p.fill('t', 'CXLL'); p.yes(); ok('写短信也能换卡', p.until(lambda: (last('/control') or {}).get('action') == 'sms.send_raw'), last('/control')); p.gone('.alert')
    # 清空
    many = lambda a, b: [row(i, '10086', '第 %d 条' % i, '26,12,17,%02d,%02d,00,+32' % (i // 60, i % 60), 0) for i in range(a, b)]; left = lambda n: len(mods()[n]['msgs']); sheet = lambda: p.page.locator('.sheet').text_content()
    go('back', 'smsv:1'); mod('1', msgs=many(1, 101)); mod('2', msgs=many(1, 31)); ok('写着卡 2 有多少条', p.until(lambda: '卡 2 · 100 条' in p.text(), 15), p.text()[:300]); p.page.wait_for_timeout(300); p.shot('clear-row')
    go('smsclear'); ok('确认时写明哪张卡、多少条、无法撤销', p.until(lambda: '卡 2 的 100 条短信将全部删除。此操作无法撤销。' in sheet()), sheet()); p.page.wait_for_timeout(200); p.shot('clear-ask'); p.page.locator('.sheet button').last.tap(); ok('取消就不删', left('1') == 100 and not last('/sms/clear'))
    go('smsclear'); p.page.wait_for_timeout(500); mod('1', msgs=many(1, 101) + [row(101, '95588', '验证码 1234', '26,12,17,23,00,00,+32')]); p.yes(); ok('看得到进度', p.until(lambda: '正在清空卡 2，已删除' in p.text(), 15), p.text()[:200]); p.shot('clear-run'); ok('说删了多少条', p.says('已删除 100 条短信', 40000), p.toast()); ok('之后才到的留着，卡 3 没动', left('1') == 1 and left('2') == 30, (left('1'), left('2'))); p.gone('.alert')
    go('smsv:-1'); mod('2', wears=1); go('smsclear'); p.until(lambda: '共' in sheet()); ok('全部：每张卡各多少条', '卡 2：1 条，卡 3：30 条，共' in sheet(), sheet()); p.page.wait_for_timeout(200); p.shot('clear-ask-all'); p.yes(); ok('没删掉的，写明哪张卡剩多少、为什么', p.says('卡 3 剩余 10 条：模块删除失败', 60000) and left('1') == 0 and left('2') == 10, p.toast()); p.shot('clear-part'); p.gone('.alert'); m = mods(); m['2'].pop('wears'); p.dev(mods=m)
    go('smsv:1'); ok('没有短信时没有这一行', p.gone('[data-a="smsclear"]')); mod('1', down=1); mod('2', msgs=[row(i, '10000', '第 %d 条' % i, '26,12,%02d,09,00,00,+32' % (i % 17 + 1), 0) for i in range(1, 98)]); go('smsv:-1'); ok('读不到、快存满都写出来', p.until(lambda: '卡 2 的短信无法读取' in p.text(), 15000) and '容量 100 条' in p.text(), p.text()[:300]); p.shot('sms-notes'); go('smsmore'); ok('再看一些', p.until(lambda: p.page.locator('.msg').count() > 60), p.page.locator('.msg').count())
    p.over['/sms'] = {}; ok('没有报错', not p.errors, p.errors)
finally: p.close()
print('失败 %d 项' % bad); sys.exit(bool(bad))
