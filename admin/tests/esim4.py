"""SIM 卡页上卡 2、卡 3 的 eSIM，两种宽度、两种颜色。esim4.py 电脑版linkd [截图目录]"""
import json, os, sys, urllib.parse, urllib.request, time
from playwright.sync_api import sync_playwright
from sim import C, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
A, M2, X2, X3, N = '8986011234567890123', '8986021234567890124', '8985200000000000222', '8985200000000000333', '8944110000000000999'
def ok(name, c, more=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(more)[:500], flush=True)
get = lambda port, path: json.load(urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{port}{path}', timeout=20))
card = lambda l, **k: get(C, f'/test4/{l - 1}/' + urllib.parse.quote(json.dumps(k)))
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    st = lambda l: get(port, '/esim?line=' + ('5G', '4G1', '4G2')[l - 1])
    def until(f, t=15):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            g.wait_for_timeout(100)
        return False
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []; g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/#/sim/esim'); text = lambda: g.inner_text('main'); tap = lambda a: g.click(f'[data-a="{a}"]'); yes = lambda: g.click('[role=dialog] [type=submit]'); has = lambda a: until(lambda: g.query_selector(f'[data-a="{a}"]'))
    def shot(n):
        if not OUT: return
        os.makedirs(OUT, exist_ok=True)
        for w in (1360, 390):
            for t in ('dark', 'light'):
                g.set_viewport_size({'width': w, 'height': 900}); g.evaluate("t=>{KEEP.set('tf.theme',t);paint()}", t); g.wait_for_timeout(200)
                g.evaluate("document.querySelector('.esl')?.scrollIntoView({block:'center'})"); g.wait_for_timeout(150); g.screenshot(path=f'{OUT}/e4-{n}-{w}-{t}.png')
        g.set_viewport_size({'width': 1360, 'height': 900}); g.evaluate("KEEP.set('tf.theme','dark');paint()")
    has('es:scan'); tap('es:scan'); ok('卡 1', has('eson:8985200000000000456'), text()[-500:]); tap('esl:1'); ok('卡 2 还没读，不显示卡 1 的内容', has('es:scan') and '未读取' in text() and '联通流量卡' not in text(), text()[-400:]); tap('es:scan'); ok('读出卡 2', has('eson:' + X2), text()[-500:]); shot('card2')
    tap('eson:' + X2); ok('确认写明卡 2', '卡 2 将断开约 30 秒' in g.inner_text('[role=dialog]')); card(2, busy=6); yes(); ok('进度写明卡 2', until(lambda: '卡 2，' in text()), text()[-500:]); tap('esl:0'); ok('看卡 1 时也写明是卡 2', until(lambda: '卡 2，' in text() and '联通流量卡' in text()), text()[-500:]); shot('other')
    ok('切换完成，卡 1 不变', until(lambda: st(2)['job']['state'] == 'done') and card(2)['modem'] == X2 and st(1)['profiles'][0]['enabled']); tap('esl:2'); has('es:scan'); tap('es:scan'); ok('读出卡 3', has('eson:' + X3)); has('esadd'); tap('esadd'); ok('添加时写明卡 3', '添加 eSIM 到卡 3' in g.inner_text('[role=dialog]')); g.fill('[role=dialog] textarea', 'LPA:1$sm.example.com$GOOD'); yes(); ok('确认写明卡 3', has('es:yes') and '安装到卡 3' in text(), text()[-400:]); shot('confirm')
    if st(3)['job']['state'] != 'confirm':       # the pictures took longer than the test's service waits for an answer
        has('es:dismiss'); tap('es:dismiss'); has('esadd'); tap('esadd'); g.fill('[role=dialog] textarea', 'LPA:1$sm.example.com$GOOD'); yes(); has('es:yes')
    tap('es:yes'); ok('只装到卡 3', until(lambda: len(st(3)['profiles']) == 4 or N in [q['iccid'] for q in st(3)['profiles']]) and N not in [q['iccid'] for q in st(1)['profiles'] + st(2)['profiles']])
    has('esdel:' + N); tap('esdel:' + N); yes(); ok('删除', until(lambda: N not in [q['iccid'] for q in st(3)['profiles']] and '删除' in text())); until(lambda: st(3)['job']['state'] == 'done'); shot('card3')
    card(3, src='1'); has('es:scan'); tap('es:scan'); ok('内置卡有说明', until(lambda: '卡 3 正在使用内置卡' in text()), text()[-400:]); shot('builtin'); card(3, src='0', csim='refused', ccho='refused'); tap('es:scan'); ok('模块拒绝有说明', until(lambda: '卡 3 的模块拒绝' in text()), text()[-400:]); shot('refused')
    g.set_viewport_size({'width': 390, 'height': 900}); g.wait_for_timeout(300); ok('手机宽度不出现横向滚动', g.evaluate("document.documentElement.scrollWidth<=390")); ok('网页没有报错', not er, er)
print('失败', bad); sys.exit(bool(bad))
