"""后台“备份与安全”里的“第三方服务”。guard.py 电脑版linkd 截图目录   （服务列表是替身；真的检测和阻止由 link/tests/service_lab.py 测）"""
import json, os, sys
from playwright.sync_api import sync_playwright
from sim import Sim
OUT = sys.argv[2]; os.makedirs(OUT, exist_ok=True); bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:600], flush=True)
SV = [dict(port=1146, name='ttyd', file='/data/topflow_tuning/ttyd', running=True, root=True, open=False, blocked=False), dict(port=6800, name='aria2c', file='/data/topflow_tuning/aria2/bin/aria2c', running=True, root=True, open=True, blocked=False), dict(port=8888, name='', file='', running=False, root=False, open=False, blocked=True)]
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server'])
    def page(w, h, mock):
        g = b.new_context(viewport={'width': w, 'height': h}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: ok('网页没有报错', 0, e))
        def r(rt):
            if rt.request.method == 'POST': j = rt.request.post_data_json; [v.update(blocked=j['block']) for v in SV if v['port'] == j['port']]
            rt.fulfill(json={'ready': True, 'services': SV})
        if mock: g.route('**/guard**', lambda rt: r(rt) if rt.request.url.split('/')[3] == 'guard' else rt.continue_())
        g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','dark')"); g.goto(f'http://127.0.0.1:{port}/admin/#/backup'); g.wait_for_timeout(1800); return g
    g = page(1360, 900, 0); ok('没有时不显示', '第三方服务' not in g.inner_text('main') and '备份与安全' in g.inner_text('main'))
    g = page(1360, 900, 1); t = g.inner_text('main'); s = lambda n: g.locator(f'[data-a="svcnet:{n}"]').get_attribute('aria-checked'); ok('列出，写明没密码', all(x in t for x in ('aria2c', 'ttyd', '端口 6800', '无需密码', '未在运行的服务')) and (s(1146), s(6800), s(8888)) == ('true', 'true', 'false'), t); g.screenshot(path=OUT + '/guard-on.png', full_page=True)
    g.evaluate("location.hash='#/home'"); g.wait_for_timeout(900); ok('首页提醒', 'aria2c 无需密码' in g.inner_text('body'), g.inner_text('body')); g.screenshot(path=OUT + '/guard-home.png'); g.evaluate("location.hash='#/backup'"); g.wait_for_timeout(900)
    g.click('[data-a="svcnet:6800"]'); g.wait_for_timeout(900); ok('阻止，不用问', s(6800) == 'false' and SV[1]['blocked'])
    g.evaluate("location.hash='#/home'"); g.wait_for_timeout(700); ok('阻止后首页不再提醒', 'aria2c' not in g.inner_text('body')); g.evaluate("location.hash='#/backup'"); g.wait_for_timeout(700)
    g.click('[data-a="svcnet:6800"]'); g.wait_for_timeout(500); ok('放开没密码的，先问', SV[1]['blocked'] and '控制设备' in g.inner_text('body')); g.get_by_role('button', name='允许', exact=True).click(); g.wait_for_timeout(900); ok('放开', s(6800) == 'true')
    g = page(390, 800, 1); ok('手机宽度不超出', not g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1')); g.locator('text=第三方服务').first.scroll_into_view_if_needed(); g.screenshot(path=OUT + '/guard-phone.png')
    b.close()
print('失败', bad); sys.exit(bool(bad))
