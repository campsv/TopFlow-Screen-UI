"""App 2.11: 远程访问和新短信提醒。   app8_flows.py RUNDIR WWW LINKD [主题 风格]"""
import json, os, shutil, sys, time; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0; ctl, pf = run + '-ctl', run + '-push'
for f in (ctl, ctl + '.log', pf, pf + '.code'):
    if os.path.exists(f): os.unlink(f)
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
def say(**k): open(ctl + '.n', 'w').write(json.dumps(k)); os.rename(ctl + '.n', ctl)
os.environ.update(SIM_CURL=ROOT + '/link/tests/fake_push.py', FAKE_REMOTE=ctl, FAKE_PUSH=pf, REMOTE_LAN='192.168.0.1')
p = Phone(run, www, linkd, saved={'theme': sys.argv[4], 'look': sys.argv[5]} if len(sys.argv) > 5 else None)
os.makedirs(run + '/bin', exist_ok=True); shutil.copy(ROOT + '/link/tests/fake_remote.py', run + '/bin/topflow-remote')
rem = lambda: json.load(p.url(LP, '/remote')); js = lambda s: p.page.evaluate(s)
leaks = lambda ip: [h for h in p.hosts if h[0] == ip and h[2]]
ok('SHA-256 和 HMAC 算得对', js("[hexOf(sha256(new TextEncoder().encode('abc'))), hexOf(sha256(new Uint8Array(0))), hexOf(sha256(new TextEncoder().encode('a'.repeat(119)))), hmac('0b'.repeat(32), 'Hi There')]") == [__import__('hashlib').sha256(x).hexdigest() for x in (b'abc', b'', b'a' * 119)] + [__import__('hmac').new(b'\x0b' * 32, b'Hi There', 'sha256').hexdigest()])
p.login(); ok('登录后记下钥匙，还没有外面的地址', p.until(lambda: p.saved.get('key') == rem()['key']) and not p.saved.get('far'), p.saved)
p.tap('tab:more'); p.tap('go:remote'); ok('远程访问页', p.has('[data-a="rmsw"]') and '通过 Tailscale 加密通道' in p.text(), p.text()); p.shot('remote-off')
p.tap('rmsw'); ok('打开', p.until(lambda: rem()['on'])); say(state='login', url='https://login.tailscale.com/a/1a2b3c4d'); ok('要登录时给按钮', p.has('[data-a="rmgo"]', 12000), p.text()); p.shot('remote-login'); p.tap('rmgo'); ok('用浏览器打开登录网址', p.asked[-1] == ['web', {'url': 'https://login.tailscale.com/a/1a2b3c4d'}], p.asked[-1:])
say(state='on', ip=p.far, name='topflow.x.ts.net', user='me@example.net', expires=int(time.time()) + 170 * 86400); ok('连上后自己记住外面的地址', p.until(lambda: p.saved.get('far') == p.far) and p.has('text=me@example.net'), p.text()); p.shot('remote-on')

p.at = 'out'; n = len(p.hosts); p.tap('back'); p.tap('tab:home'); ok('出门后自己换到外面的地址', p.until(lambda: any(h[0] == p.far and h[2] for h in p.hosts[n:])) and p.has('text=远程'), p.hosts[-5:]); ok('没有断开的提示', '连接断开' not in p.text(), p.text()[:200]); p.shot('home-away')
p.tap('tab:sms'); ok('在外面看短信', p.has('.msg')); c = len(p.sent); r = js("ask(9470,'POST','/sms/send',{card:'4G1',to:'10086',text:'cxll'}).then(r=>r.status)"); ok('在外面发短信，只发一次', r == 200 and [x for x in p.sent[c:] if x[0] == '/sms/send'] == [['/sms/send', {'card': '4G1', 'to': '10086', 'text': 'cxll'}]], [r, p.sent[c:]])
n = len(p.hosts); p.token = 'test-token-new'; p.saved['password'] = PASSWORD; ok('登录过期，在外面也能自己重新登录', p.until(lambda: p.saved.get('token') == 'test-token-new', 20) and (p.far, '/auth/login', True) in p.hosts[n:] and p.saved['ip'] == '192.168.0.1', [p.saved, p.hosts[n:][:6]])

p.at = 'cafe'; n = len(p.hosts); js("door.till=0;door.ip=''"); p.page.wait_for_timeout(5000); ok('别人的无线局域网里也有 192.168.0.1：不把登录给它，照样连得上', not [h for h in p.hosts[n:] if h[0] == '192.168.0.1' and h[2]] and any(h[0] == p.far and h[2] for h in p.hosts[n:]), p.hosts[n:][:9])
p.vpn = False; n = len(p.hosts); ok('没开 Tailscale：说清楚', p.until(lambda: js('fails') > 1, 45), js('fails')); js("S=null;paint()"); ok('提示不是你的 TopFlow', p.has('text=非已登录的 TopFlow', 15000) and '打开 Tailscale' in p.text(), p.text()); p.shot('stranger'); ok('还是没有把登录给它', not leaks('192.168.0.1') or all(h not in p.hosts[n:] for h in leaks('192.168.0.1')), p.hosts[n:][:9])
p.at = 'home'; n = len(p.hosts); ok('回家后自己接上，改回家里的地址', p.until(lambda: any(h[0] == '192.168.0.1' and h[2] for h in p.hosts[n:]), 30) and p.until(lambda: js('!!S&&!away()'), 15), p.hosts[-5:])
p.at = 'out'; js("door.till=0"); p.until(lambda: js('away()'), 20); p.at = 'home'; js("door.till=0"); ok('从外面直接换回家里', p.until(lambda: js('!away()'), 20))

js("stack=[];open('more');open('remote')"); p.has('[data-a="almsw"]'); p.tap('almsw'); ok('没有地址先问', p.has('.sheet') and 'ntfy' in p.page.locator('.sheet').inner_text()); p.shot('alert-ask'); p.fill('t', 'abc'); p.yes(); ok('不对的会说', p.has('.sheet .err')); p.fill('t', 'https://api.day.app/KeyKey99/这里改成你自己的推送内容'); p.yes()
ok('存好并发了测试', p.until(lambda: rem()['alert']['on'] and rem()['alert']['to'] == 'https://api.day.app/KeyKey99' and os.path.exists(pf)), rem()['alert']); ok('页面写着用 Bark', p.has('text=通过 Bark 推送')); p.shot('remote-alert'); p.until(lambda: not js('busy')); p.tap('almsw'); ok('关闭', p.until(lambda: not rem()['alert']['on']))
p.until(lambda: not js('busy')); p.tap('rmout'); p.yes(); ok('退出账号', p.until(lambda: '["order", "logout"]' in open(ctl + '.log').read())); p.until(lambda: not js('busy')); p.tap('rmsw'); p.yes(); ok('关掉远程访问，外面的地址也不留', p.until(lambda: not rem()['on']) and p.until(lambda: not p.saved.get('far')), p.saved)
p.over['/remote'] = {}; ok('没有报错', not p.errors, p.errors); p.close()
print('失败 %d 项' % bad); sys.exit(bool(bad))
