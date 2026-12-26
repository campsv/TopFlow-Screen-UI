"""后台的清空短信，点一遍。smsclear.py 电脑版linkd [截图目录]"""
import json, os, sys, time, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import C, P, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0; no = urllib.request.build_opener(urllib.request.ProxyHandler({}))
def ok(n, c, x=''): global bad; bad += not c; print('通过' if c else '失败', n, '' if c else str(x)[:600], flush=True)
card = lambda **k: json.load(no.open(f'http://127.0.0.1:{C}/dev/' + urllib.parse.quote(json.dumps(k)), timeout=20))
def until(f, s=15):
    e = time.time() + s; r = f()
    while not r and time.time() < e: time.sleep(.2); r = f()
    return r
def mod(n, **k): m = card()['mods']; m[n].update(k); card(mods=m)
many = lambda a, b: [{'id': str(i), 'number': '10086', 'content': ('第 %d 条' % i).encode('utf-16-be').hex().upper(), 'tag': '0', 'date': '26,12,17,%02d,%02d,00,+32' % (i // 60, i % 60)} for i in range(a, b)]; left = lambda n: len(card()['mods'][n]['msgs'])
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    mod('1', msgs=many(1, 101)); mod('2', msgs=many(1, 31))
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/#/sms'); g.wait_for_timeout(1500)
    act = lambda a: f'[data-a="{a}"]:visible'; txt = lambda: g.inner_text('body'); dlg = lambda: g.inner_text('.dlg')
    def tap(a): g.locator(act(a)).first.click(); g.wait_for_timeout(300)
    def yes(): g.locator('.dlg [type=submit]').click(); g.wait_for_timeout(200)
    def still(s=90): until(lambda: not g.locator('.busy').count(), s); g.wait_for_timeout(300)
    def shot(n):
        if not OUT: return
        os.makedirs(OUT, exist_ok=True)
        for w, h, d in ((1360, 900, 'dark'), (1360, 900, 'light'), (390, 844, 'dark')):
            g.set_viewport_size({'width': w, 'height': h}); g.evaluate("t=>localStorage.setItem('tf.theme',t)", d); g.evaluate('paint()'); g.wait_for_timeout(250); g.screenshot(path=f'{OUT}/{n}-{w}-{d}.png')
            if g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1'): ok(f'{n} 在 {w} 宽时没有超出屏幕', False)
        g.set_viewport_size({'width': 1360, 'height': 900})
    ok('三张卡都读到', until(lambda: '第 100 条' in txt(), 40), txt()[:300]); tap('v:smsc:1'); ok('按钮跟着选中的卡', '清空卡 2 的短信' in txt()); shot('clear-row')
    tap('smsclear'); ok('确认时写明哪张卡、多少条、无法撤销', '卡 2 的 100 条短信将全部删除。此操作无法撤销。' in dlg(), dlg()); shot('clear-ask'); g.keyboard.press('Escape'); g.wait_for_timeout(300); ok('取消就不删', left('1') == 100)
    tap('smsclear'); mod('1', msgs=many(1, 102)); yes(); ok('看得到进度', until(lambda: '正在清空卡 2，已删除' in txt()), txt()[:300]); shot('clear-run'); ok('说删了多少条', until(lambda: '已删除 100 条短信' in txt(), 40), txt()[-300:]); still(); ok('之后才到的留着，卡 3 没动', left('1') == 1 and left('2') == 30, (left('1'), left('2')))
    mod('2', wears=1); tap('v:smsc:'); tap('smsclear'); ok('全部：每张卡各多少条', '卡 2：1 条，卡 3：30 条，共 ' in dlg(), dlg()); shot('clear-ask-all'); yes(); ok('没删掉的，写明哪张卡剩多少、为什么', until(lambda: '卡 3 剩余 10 条：模块删除失败' in txt(), 60), txt()[-300:]); shot('clear-part'); still(); ok('只剩没删掉的', left('1') == 0 and left('2') == 10)
    tap('v:smsc:1'); ok('没有短信时没有这个按钮', until(lambda: '卡 2 无短信' in txt()) and not g.locator(act('smsclear')).count()); shot('clear-none')
    ok('没有报错', not er, er)
print('失败 %d 项' % bad); sys.exit(bool(bad))
