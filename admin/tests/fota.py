"""后台“软件更新”里的“阻止系统更新”。fota.py 电脑版linkd 截图目录"""
import glob, json, os, shutil, sys, time
from playwright.sync_api import sync_playwright
from sim import R, Sim
OUT = sys.argv[2]; os.makedirs(OUT, exist_ok=True); bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:600], flush=True)
S = Sim(sys.argv[1])
with S as port, sync_playwright() as p:
    b = p.chromium.launch(args=['--no-proxy-server'])
    def page(w, h, dark):
        g = b.new_context(viewport={'width': w, 'height': h}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: ok('网页没有报错', 0, e))
        g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','%s')" % ('dark' if dark else 'light')); g.goto(f'http://127.0.0.1:{port}/admin/#/update'); g.wait_for_timeout(1800); return g
    g = page(1360, 900, 1); ok('没有这项服务时不显示', '中兴系统更新' not in g.inner_text('main')); os.makedirs(S.t + '/scripts'); shutil.copy(R + '/link/tests/fake_fota.sh', S.t + '/scripts/fota.sh')
    S.p[-1].terminate(); S.p[-1].wait(); import subprocess        # 重新启动服务，开机就会运行一次
    env = dict(l.split('=', 1) for l in open(f'/proc/{S.p[2].pid}/environ').read().split('\0') if '=' in l); S.p[-1] = subprocess.Popen([S.linkd], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); time.sleep(3)
    g = page(1360, 900, 1); sw = g.locator('[data-a="fota"]'); ok('装好就是打开的', sw.get_attribute('aria-checked') == 'true' and '均停用' in g.inner_text('main'), g.inner_text('main')); g.screenshot(path=OUT + '/fota-on.png', full_page=True)
    sw.click(); g.wait_for_timeout(400); g.screenshot(path=OUT + '/fota-ask.png'); ok('关闭前先问', '可能被移除' in g.inner_text('body')); g.get_by_role('button', name='允许', exact=True).click(); g.wait_for_timeout(1500)
    ok('允许', sw.get_attribute('aria-checked') == 'false' and open(S.t + '/fota.log').read().split()[-1] == 'off', open(S.t + '/fota.log').read()); g.screenshot(path=OUT + '/fota-off.png', full_page=True)
    sw.click(); g.wait_for_timeout(1500); ok('再阻止，不用问', sw.get_attribute('aria-checked') == 'true')
    open(S.t + '/fota.now', 'w').write('"mode":true,"poll":false,"hosts":true,"installing":false,"package":false'); g.request.post(f'http://127.0.0.1:{port}/dev/fota', data=json.dumps({'on': True}), headers={'authorization': 'Bearer test-token-123'}); g = page(390, 800, 0); ok('只有一部分生效时说明', '部分未生效' in g.inner_text('main')); ok('手机上不超出屏幕', not g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1')); g.screenshot(path=OUT + '/fota-phone.png', full_page=True)
    open(S.t + '/fota.now', 'w').write('"mode":true,"poll":true,"hosts":true,"installing":true,"package":true'); g.request.post(f'http://127.0.0.1:{port}/dev/fota', data=json.dumps({'on': True}), headers={'authorization': 'Bearer test-token-123'}); g = page(390, 800, 1); g.locator('[data-a="fota"]').click(); g.wait_for_timeout(300); ok('正在安装时不能切换', '请勿断电' in g.inner_text('body') and open(S.t + '/fota.log').read().split()[-1] == 'on')
    b.close()
print('失败', bad); sys.exit(bool(bad))
