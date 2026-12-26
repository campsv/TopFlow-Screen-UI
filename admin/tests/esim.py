"""SIM 卡页的 eSIM 通知：待发送、发送、重新发送、移除，两种宽度、两种颜色。esim.py 电脑版linkd [截图目录]"""
import json, os, sys, time, urllib.parse, urllib.request
from playwright.sync_api import sync_playwright
from sim import C, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
B, T = '8985200000000000456', '8901260000000000789'
def ok(name, c, more=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(more)[:500], flush=True)
get = lambda port, path: json.load(urllib.request.build_opener(urllib.request.ProxyHandler({})).open(f'http://127.0.0.1:{port}{path}', timeout=20))
card = lambda **k: get(C, '/test/' + urllib.parse.quote(json.dumps(k)))
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    st = lambda: get(port, '/esim'); told = lambda: [x[0] for x in card()['sent']].count('handleNotification')
    def until(f, t=15):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            g.wait_for_timeout(150)
        return False
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []; g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/#/sim/esim'); text = lambda: g.inner_text('main'); tap = lambda a: g.click(f'[data-a="{a}"]'); yes = lambda: g.click('[role=dialog] [type=submit]')
    def shot(n):
        if not OUT: return
        os.makedirs(OUT, exist_ok=True)
        for w in (1360, 390):
            for t in ('dark', 'light'):
                g.set_viewport_size({'width': w, 'height': 900}); g.evaluate("t=>{KEEP.set('tf.theme',t);paint()}", t); g.wait_for_timeout(250)
                g.evaluate("[...document.querySelectorAll('b')].find(x=>x.textContent==='eSIM 通知')?.scrollIntoView({block:'center'})"); g.wait_for_timeout(150); g.screenshot(path=f'{OUT}/esim-{n}-{w}-{t}.png')
        g.set_viewport_size({'width': 1360, 'height': 900}); g.evaluate("KEEP.set('tf.theme','dark');paint()")
    g.wait_for_selector('[data-a="es:scan"]'); tap('es:scan'); ok('读卡后没有通知', until(lambda: '暂无通知' in text()), text()[-600:]); shot('none')
    card(offline=1); tap('eson:' + B); yes(); ok('没网时切换：两条待发送，写明原因', until(lambda: st()['receipts'] == 2 and '发送失败' in text() and '未联网' in text() and '停用' in text()), text()[-600:])
    tap('esn:all'); ok('没网时全部发送：说明几条没发出', until(lambda: '2 条未发送' in text()), text()[-800:]); shot('failed'); tap('es:dismiss')
    card(offline=0); ok('有网后自动补发，页面跟着变', until(lambda: st()['receipts'] == 0 and text().count('已发送') == 2, 30), [st()['notes'], text()[-500:]])
    k = told(); g.click('[data-a^="esn:send:s"]'); ok('重新发送', until(lambda: '通知已发送' in g.inner_text('body')) and told() == k + 1, told() - k); shot('sent')
    card(receipts=[[60, 0x10, 'deaf.example.com', '8944000000000000001', None], [61, 0x40, 'deaf.example.com', T, None]]); until(lambda: st()['job']['state'] != 'running'); tap('es:scan'); ok('只有尾号的也列出来', until(lambda: '尾号 0001' in text() and g.query_selector('[data-a="esn:forget:n60"]')), text()[-600:])
    tap('esn:send:n61'); ok('服务器拒收', until(lambda: st()['job']['state'] == 'failed' and '拒收（500）' in text()), text()[-600:]); tap('es:dismiss'); g.wait_for_selector('[data-a="esn:forget:n60"]'); shot('mixed')
    tap('esn:forget:n60'); g.wait_for_timeout(300); g.click('[role=dialog] button:not([type=submit])'); g.wait_for_timeout(300); ok('取消就不移除', st()['receipts'] == 2); tap('esn:forget:n60'); yes(); ok('移除一条', until(lambda: [x['seq'] for x in st()['notes']] == [61] and not g.query_selector('[data-a="esn:forget:n60"]')), st()['notes'])
    g.set_viewport_size({'width': 390, 'height': 900}); g.wait_for_timeout(300); ok('手机宽度不出现横向滚动', g.evaluate("document.documentElement.scrollWidth<=390&&[...document.querySelectorAll('.es table')].every(t=>t.scrollWidth<=t.parentElement.clientWidth+1)"), g.evaluate("[...document.querySelectorAll('.es table')].map(t=>[t.scrollWidth,t.parentElement.clientWidth])")); ok('网页没有报错', not er, er)
print('失败', bad); sys.exit(bool(bad))
