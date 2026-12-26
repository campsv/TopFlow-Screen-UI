"""后台的远程访问页和新短信提醒，点一遍。remote.py 电脑版linkd [截图目录]"""
import json, os, shutil, sys, tempfile, time, urllib.request
from playwright.sync_api import sync_playwright
from sim import P, R, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0; no = urllib.request.build_opener(urllib.request.ProxyHandler({})); d = tempfile.mkdtemp(); ctl, pf = d + '/ctl', d + '/push'
os.environ.update(SIM_CURL=R + '/link/tests/fake_push.py', FAKE_REMOTE=ctl, FAKE_PUSH=pf, REMOTE_LAN='192.168.0.1')
def ok(n, c, x=''): global bad; bad += not c; print('通过' if c else '失败', n, '' if c else str(x)[:600], flush=True)
def api(path): return json.load(no.open(urllib.request.Request(f'http://127.0.0.1:{P}{path}', None, {'authorization': 'Bearer test-token-123'}), timeout=60))
def until(f, s=15):
    e = time.time() + s; r = f()
    while not r and time.time() < e: time.sleep(.2); r = f()
    return r
def say(**k): open(ctl + '.n', 'w').write(json.dumps(k)); os.rename(ctl + '.n', ctl)
S = Sim(sys.argv[1])
with S as port, sync_playwright() as p:
    home = S.t; os.makedirs(home + '/bin', exist_ok=True); shutil.copy(R + '/link/tests/fake_remote.py', home + '/bin/topflow-remote')
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/#/remote'); g.wait_for_timeout(1500)
    txt = lambda: g.inner_text('#main'); act = lambda a: f'[data-a="{a}"]:visible'
    def tap(a): g.locator(act(a)).first.click(); g.wait_for_timeout(250)
    def yes(): g.locator('.dlg [type=submit]').click(); g.wait_for_timeout(300)
    def sees(t, s=15): return until(lambda: t in txt(), s)
    def still(s=30): until(lambda: not g.locator('.busy').count(), s); g.wait_for_timeout(300)
    def shot(n):
        if not OUT: return
        os.makedirs(OUT, exist_ok=True); g.wait_for_timeout(2600)
        for w, h, c in ((1360, 900, 'light'), (390, 844, 'dark')):
            g.set_viewport_size({'width': w, 'height': h}); g.evaluate("t=>localStorage.setItem('tf.theme',t)", c); g.wait_for_timeout(300); g.screenshot(path=f'{OUT}/{n}-{w}.png', full_page=True)
            if g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1'): ok(f'{n} 在 {w} 宽时没有超出屏幕', False)
        g.set_viewport_size({'width': 1360, 'height': 900}); g.evaluate("t=>localStorage.setItem('tf.theme',t)", 'light')
    ok('一开始是关的', sees('已关闭') and sees('默认关闭') and not api('/remote')['on'], txt()[:300]); shot('off')
    tap('rmsw'); still(); ok('打开', api('/remote')['on']); say(state='login', url='https://login.tailscale.com/a/1a2b3c4d5e6f'); ok('出现登录按钮和二维码', sees('将 TopFlow 添加到') and g.locator('a.btn.fill').get_attribute('href').endswith('/a/1a2b3c4d5e6f') and g.locator('.qr svg').count() == 1, txt()[:500]); shot('login')
    say(state='login', url='javascript:alert(1)'); ok('奇怪的网址不做成链接', until(lambda: 'javascript' in api('/remote')['url']) and sees('正在获取登录网址') and not g.locator('a.btn.fill').count())
    say(state='approve'); ok('要批准时说清楚', sees('等待批准'))
    say(state='on', ip='100.101.102.103', name='topflow.tail1234.ts.net', user='me@example.net', expires=int(time.time()) + 180 * 86400); ok('连上后给出地址、账号、到期', sees('100.101.102.103') and sees('me@example.net') and sees('Disable key expiry'), txt()[:500]); shot('on')
    tap('almsw'); ok('没填过地址，先问', g.locator('.dlg').count() == 1 and '装 Bark' in g.inner_text('.dlg')); 
    if OUT: g.screenshot(path=OUT + '/ask.png')
    g.fill('[data-f=t]', 'day.app/x'); yes(); ok('填得不对会说', g.locator('.dlg .err:visible').count() == 1); g.fill('[data-f=t]', 'https://api.day.app/AbCdEf123/这里改成你自己的推送内容'); yes(); still(); g.wait_for_timeout(1500); still()
    a = api('/remote')['alert']; ok('从 Bark 复制的整条也认得，存好并发了测试', a['on'] and a['to'] == 'https://api.day.app/AbCdEf123' and a['sent_at'] and os.path.exists(pf), a); ok('页面上写着送到了', sees('上次送达'))
    open(pf + '.code', 'w').write('400'); tap('almtest'); still(); ok('没送到会说原因', sees('请重新复制'), txt()[:900]); os.unlink(pf + '.code'); tap('almsw'); still(); ok('关掉提醒', not api('/remote')['alert']['on'])
    g.evaluate("location.hash='#/sms'"); g.wait_for_timeout(800); tap('v:s_sms:set'); ok('短信页也有这个开关', sees('新短信推送提醒')); shot('sms'); g.evaluate("location.hash='#/remote'"); g.wait_for_timeout(800)
    os.unlink(ctl); tap('rmout'); yes(); still(); ok('退出账号', until(lambda: ['order', 'logout'] in [json.loads(l) for l in open(ctl + '.log')]) and sees('正在连接')); tap('rmsw'); yes(); still(); ok('关闭', not api('/remote')['on'] and sees('已关闭')); ok('没有报错', not er, er); b.close()
shutil.rmtree(d); print('失败', bad); sys.exit(bool(bad))
