"""卡 2、卡 3 的 eSIM：选卡、读取、切换、扫码安装时先问装到哪张卡、通知、旧版设备。   esim4_flows.py RUNDIR WWW LINKD"""
import sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
p = Phone(run, www, linkd); A, M2, X2, X3 = '8986011234567890123', '8986021234567890124', '8985200000000000222', '8985200000000000333'
def go(*a):
    for x in a: p.tap(x)
st = lambda l: json.load(p.url(LP, '/esim?line=' + ('5G', '4G1', '4G2')[l - 1]))
card = lambda l, **k: json.load(p.url(CP, f'/test4/{l - 1}/' + urllib.parse.quote(json.dumps(k))))
row = lambda i: f'[data-a="go:esim1:{i}"]'; many = lambda: [len(st(l)['profiles']) for l in (1, 2, 3)]
def shot(n): p.page.evaluate("[...document.querySelectorAll('.group')].pop()?.scrollIntoView()"); p.shot(n)
try:
    p.has('#login'); p.login(); go('go:sim'); ok('打开时是卡 1', p.has(row(A)) and p.page.locator('[data-a="esl:0"].on').count() == 1, p.text()); shot('e4-card1')
    go('esl:1'); ok('卡 2 打开就读', p.has(row(X2)) and not p.page.locator(row(A)).count(), p.text()); shot('e4-card2'); go('esl:2'); ok('卡 3 打开就读', p.has(row(X3)), p.text()); shot('e4-card3'); go('esl:1'); p.has(row(X2))
    go('go:esim1:' + X2); ok('写明断开的是卡 2', '卡 2 将断开约 30 秒' in p.text(), p.text()); p.shot('e4-one'); go('es:on'); ok('确认里写明卡 2', '卡 2 将断开' in p.page.locator('.sheet').inner_text()); p.shot('e4-sure'); card(2, busy=6); p.yes(); ok('进度写明卡 2', p.until(lambda: '卡 2 · ' in p.text()), p.text()); shot('e4-run')
    go('sim:1:1'); ok('操作期间不能换卡 2 的卡槽', '完成后再切换' in p.toast(), p.toast()); go('esl:0'); ok('看卡 1 时也写明是卡 2 在操作', p.has(row(A)) and p.until(lambda: '卡 2 · ' in p.text()), p.text()); shot('e4-other')
    ok('切换完成', p.says('卡 2 已切换到 Asia Data') and card(2)['modem'] == X2 and st(1)['profiles'][0]['enabled'], p.toast())
    # 外面扫到的码先问装到哪张卡
    p.page.evaluate("void open('home')"); p.page.wait_for_timeout(400); p.page.evaluate("void hostText('LPA:1$sm.example.com$GOOD-1','camera')"); ok('先问装到哪张卡', p.has('.sheet [data-o="2"]')); p.shot('e4-ask'); p.page.locator('.sheet [data-o="2"]').tap(); p.yes()
    ok('确认写明卡 3', p.has('[data-a="es:yes"]') and '安装到卡 3' in p.text(), p.text()); shot('e4-confirm'); go('es:yes'); ok('装好后问要不要切换，写明卡 3', p.until(lambda: p.page.locator('.sheet').count() == 1) and '卡 3 将断开' in p.page.locator('.sheet').inner_text() and many() == [3, 2, 4], many()); p.shot('e4-done'); p.no()
    go('code'); p.fill('c', 'LPA:1$sm.example.com$DUP'); p.yes(); ok('在 SIM 卡页就装到正在看的卡', p.has('[data-a="es:no"]') and '安装到卡 3' in p.text(), p.text()); go('es:no'); p.until(lambda: st(3)['job']['state'] == 'cancelled'); ok('取消后没有装', many() == [3, 2, 4])
    N = '8944110000000000999'; p.has(row(N)); go('go:esim1:' + N, 'es:del'); ok('删除要确认', '无法恢复' in p.page.locator('.sheet').inner_text()); p.shot('e4-del'); p.yes(); ok('删除', p.says('已删除') and many() == [3, 2, 3], many())
    go('go:esnote'); ok('通知按卡分开', p.until(lambda: '删除通知' in p.text()), p.text()); p.shot('e4-notes'); go('esl:1'); ok('卡 2 的通知', p.until(lambda: '启用通知' in p.text() and '删除通知' not in p.text()), p.text()); p.shot('e4-notes2'); go('back')
    card(2, src='1'); go('es:scan'); ok('内置卡有说明', p.until(lambda: '卡 2 正在使用内置卡' in p.text()), p.text()); shot('e4-builtin'); card(2, src='0', kind='none'); go('es:scan'); ok('没插卡有说明', p.until(lambda: '卡 2 未插卡' in p.text()), p.text()); shot('e4-none'); go('es:dismiss'); p.page.wait_for_timeout(500); shot('e4-none2')
    card(2, kind='plain'); go('es:scan'); ok('普通卡有说明', p.until(lambda: '插入卡 2 卡槽' in p.text()), p.text()); shot('e4-ordinary'); card(2, kind='euicc', csim='refused', ccho='refused'); go('es:scan'); ok('模块拒绝有说明', p.until(lambda: '模块拒绝' in p.text()), p.text()); shot('e4-refused')
    # 旧设备：不给选卡，也不把卡 1 的内容当成别的卡
    e = st(1); [e.pop(k) for k in ('lines', 'line')]; e['job'].pop('line'); e['job'].update(state='', kind=''); p.over['/esim'] = e; p.page.evaluate("X.esim=null;X.esl=0;paint()"); ok('旧版设备只有卡 1，不显示选卡', p.has(row(A), 12000) and not p.page.locator('[data-a="esl:0"]').count(), p.text()); shot('e4-old')
    p.page.evaluate("X.esl=1;X.esim=null;void load.esim().then(paint)"); ok('旧版设备上回到卡 1', p.until(lambda: p.page.evaluate('X.esl') == 0)); p.over.clear()
    ok('页面没有报错', not p.errors, p.errors)
finally: p.close()
print('失败', bad); sys.exit(bool(bad))
