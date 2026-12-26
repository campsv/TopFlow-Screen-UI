#!/usr/bin/env python3
"""远程访问和新短信提醒：开关、登录、退出、程序停了、换地址、证明是自己，提醒只说哪张卡。   test_remote.py LINKD"""
import hashlib, hmac, json, os, shutil, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request
os.environ['TZ'] = 'Asia/Shanghai'; time.tzset()
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29470, 29471; bad = 0
me = subprocess.run(['hostname', '-I'], capture_output=True, text=True).stdout.split()[0]
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:900], flush=True)
no = urllib.request.build_opener(urllib.request.ProxyHandler({}))
def http(port, path, body=None, host='127.0.0.1', token=''):
    try:
        with no.open(urllib.request.Request(f'http://{host}:{port}{path}', None if body is None else json.dumps(body).encode(), {'authorization': 'Bearer ' + token} if token else {}), timeout=60) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
def until(f, s=10):
    e = time.time() + s
    while time.time() < e:
        if f(): return True
        time.sleep(.1)
    return False
rem = lambda: http(LP, '/remote')[1]; post = lambda p, **k: http(LP, '/remote/' + p, k)
u16 = lambda t: t.encode('utf-16-be').hex().upper()
row = lambda i, text, date, tag=1: {"id": str(i), "number": '95588', "content": u16(text), "tag": str(tag), "date": date}
d = tempfile.mkdtemp(); ctl, pf = d + '/ctl', d + '/push'; sim = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
def say(**k): open(ctl + '.n', 'w').write(k.pop('raw', '') or json.dumps(k)); os.rename(ctl + '.n', ctl)
def log(): return [json.loads(l) for l in open(ctl + '.log')] if os.path.exists(ctl + '.log') else []
def pushed(): return [json.loads(l) for l in open(pf)] if os.path.exists(pf) else []
def mods(n, **k): m = dev()['mods']; m[n].update(k); dev(mods=m)
until(lambda: subprocess.run(['curl', '-sf', '--noproxy', '*', f'http://127.0.0.1:{DP}/state'], capture_output=True).returncode == 0)
err = open(d + '/err', 'w')
def start():
    q = subprocess.Popen([BIN, str(LP)], stderr=err, env=dict(os.environ, LINK_QMI_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_push.py', LINK_DIR=d, LINK_QUICK='1', LINK_LAN_ALL='1', LINK_HOME=d, LINK_MWAN3='/bin/true', REMOTE_LAN='192.168.0.1', FAKE_REMOTE=ctl, FAKE_PUSH=pf, HTTPS_PROXY='http://127.0.0.1:1', TS_AUTHKEY='x'))
    until(lambda: subprocess.run(['curl', '-sf', '--noproxy', '*', f'http://127.0.0.1:{LP}/version'], capture_output=True).returncode == 0); return q
p = start()
try:
    r = rem(); ok('一开始是关的，也没有提醒', not r['on'] and r['state'] == 'off' and not r['alert']['on'] and r['alert']['to'] == '' and not r['installed'], r)
    c, r = post('set', on=True); ok('没有程序时开不了，说原因', c == 409 and '重新安装' in r['error'], r)
    os.makedirs(d + '/bin', exist_ok=True); shutil.copy(HERE + '/fake_remote.py', d + '/bin/topflow-remote')
    c, r = post('set', on=True); ok('打开', c == 200 and r['on'] and r['state'] == 'starting', r)
    ok('只交给它两个端口，敲局域网地址，不带代理和别的设置', until(lambda: log()) and log()[0] == ['start', ['topflow', '192.168.0.1', '9470', '9461'], []], log())
    say(state='login', url='https://login.tailscale.com/a/abc'); ok('要登录：给出网址', until(lambda: rem()['state'] == 'login') and rem()['url'].endswith('/a/abc'), rem())
    say(state='on', ip='100.101.1.2', name='topflow.x.ts.net', user='me@example.net', expires=1800000000); ok('登录好了', until(lambda: rem()['state'] == 'on') and (rem()['ip'], rem()['url'], rem()['expires']) == ('100.101.1.2', '', 1800000000), rem())

    k = rem()['key']; n = os.urandom(16).hex(); h = lambda q: http(LP, '/remote/hello' + q, host=me)
    ok('不带登录也答得出证明，而且是对的', h('?n=' + n) == (200, {'proof': hmac.new(bytes.fromhex(k), ('topflow ' + n).encode(), hashlib.sha256).hexdigest()}), h('?n=' + n))
    ok('问得不对的不答', [h(q)[0] for q in ('', '?n=', '?n=12', '?n=' + 'G' * 32, '?n=' + 'a' * 33, '?m=' + n)] == [400] * 6)
    ok('别的都要登录', [http(LP, x, host=me)[0] for x in ('/remote', '/sms', '/dev')] == [401] * 3 and http(LP, '/remote/set', {'on': False}, me)[0] == 401)
    kk = http(LP, '/admin/keys', {'name': 'x', 'ro': False})[1]['fresh']; ok('给别的程序的钥匙看不到，也改不了', http(LP, '/dev', None, me, kk)[0] == 200 and http(LP, '/remote', None, me, kk)[0] == 401 and http(LP, '/remote/set', {'on': False}, me, kk)[0] == 401)
    ok('备份里没有钥匙', k not in json.dumps(http(LP, '/care/backup')[1])); ok('设置只有自己能读', os.stat(d + '/remote.json').st_mode & 0o77 == 0)

    os.unlink(ctl); c, r = post('logout'); ok('退出账号', c == 200 and r['state'] == 'starting' and until(lambda: ['order', 'logout'] in log()) and until(lambda: sum(x[0] == 'start' for x in log()) == 2), log()); ok('没登录时无法再退', post('logout')[0] == 409)
    say(raw='die'); ok('程序停了：说明白，自己再启动', until(lambda: rem()['state'] == 'down' and '重新启动' in rem()['why']) and (say(state='on', ip='100.101.1.3') or until(lambda: rem()['ip'] == '100.101.1.3', 15)), rem())
    say(raw='不是 JSON'); time.sleep(.5); ok('乱报的不理', rem()['ip'] == '100.101.1.3', rem()); say(state='on', ip='100.101.1.3')
    n0 = len(log()); p.terminate(); p.wait(); ok('服务停了，它也跟着停', until(lambda: ['end'] in log()[n0:]), log()); p = start(); ok('重新启动后自己接上，钥匙不变', until(lambda: rem()['state'] == 'on') and rem()['key'] == k, rem())
    c, r = post('set', on=False); ok('关闭', r['state'] == 'off' and until(lambda: log()[-1] == ['end']) and until(lambda: rem()['state'] == 'off') and rem()['ip'] == '', log()); ok('开关要说清楚', post('set')[0] == 400 and post('burn')[0] == 404)

    # 提醒
    until(lambda: all(x['ok'] for x in http(LP, '/sms/state')[1]['cards'])); ok('没填地址开不了', post('alert', on=True)[0] == 400 and not rem()['alert']['on'] and post('test')[0] == 400)
    no_ = ['http://api.day.app/abcdef', 'https://api.day.app/', 'https://api.day.app', 'https://a@b.c/xxxx', 'https://api.day.app/a"b', 'https://localhost/xxxx', 'https://ntfy.sh/a?b=cd', 'file:///etc/passwd', 'https://x.cn/' + 'a' * 300]
    ok('不对的地址都不收', [post('alert', on=True, to=x)[0] for x in no_] == [400] * len(no_)); ok('自己架的要说是哪种', post('alert', to='https://push.me.cn/abcdef')[0] == 400 and post('alert', to='https://push.me.cn/abcdef', kind='ntfy')[1]['alert']['kind'] == 'ntfy')
    c, r = post('alert', on=True, to='https://api.day.app/KeyKeyKey/'); ok('打开提醒', c == 200 and r['alert']['on'] and r['alert']['kind'] == 'bark', r); time.sleep(3); ok('原来就有的不提醒', pushed() == [], pushed())
    mods('2', msgs=[row(5, '验证码 778899', '26,12,20,08,00,00,+32')]); ok('卡 3 来了一条', until(lambda: pushed()) and pushed()[0] == ['https://api.day.app/push', {'device_key': 'KeyKeyKey', 'title': 'TopFlow', 'body': '卡 3 有新短信', 'group': 'TopFlow'}], pushed())
    time.sleep(3); ok('只说一次，不带内容和号码', len(pushed()) == 1 and '778899' not in open(pf).read() and '95588' not in open(pf).read(), pushed()); ok('记下送到的时间', abs(rem()['alert']['sent_at'] - time.time()) < 15 and not rem()['alert']['error'])
    mods('2', msgs=[row(5, 'a', '26,12,20,08,00,00,+32'), row(6, '我发的', '26,12,20,08,10,00,+32', 2), row(7, '看过的', '26,12,20,08,11,00,+32', 0)]); time.sleep(3); ok('自己发的、已经看过的不提醒', len(pushed()) == 1, pushed())
    open(pf + '.code', 'w').write('6'); mods('2', msgs=[row(8, 'b', '26,12,20,09,00,00,+32')]); until(lambda: len(pushed()) >= 2); ok('没网时说原因，过一会儿再送', until(lambda: '发送失败' in rem()['alert']['error']), rem()['alert'])
    mods('1', msgs=[row(1, '旧', '26,12,16,20,41,07,+32'), row(9, 'c', '26,12,20,09,01,00,+32')]); time.sleep(2.5); os.unlink(pf + '.code'); ok('有网后合成一条', until(lambda: pushed()[-1][1]['body'] == '卡 2、卡 3 有新短信' and not rem()['alert']['error']), [pushed()[1:], rem()['alert'], http(LP, '/sms/state')[1]]); n1 = len(pushed()); time.sleep(3); ok('送到了就不再送', len(pushed()) == n1)
    p.terminate(); p.wait(); mods('2', msgs=[row(10, 'd', '26,12,20,10,00,00,+32')]); p = start(); ok('重新启动期间来的也提醒', until(lambda: len(pushed()) == n1 + 1), pushed()[n1:]); time.sleep(2); ok('重新启动后旧的不重复', len(pushed()) == n1 + 1, pushed()[n1:])
    c, r = post('alert', to='https://ntfy.sh/topflow-abc'); c, r = post('test'); ok('ntfy 也行，能试一下', c == 200 and pushed()[-1][0] == 'https://ntfy.sh/' and pushed()[-1][1]['topic'] == 'topflow-abc' and '测试' in pushed()[-1][1]['message'], pushed()[-1])
    open(pf + '.code', 'w').write('400'); c, r = post('test'); ok('服务器不认：说原因', c == 502 and '重新复制' in r['error'], r); os.unlink(pf + '.code')
    post('alert', on=False); n2 = len(pushed()); mods('2', msgs=[row(11, 'e', '26,12,20,11,00,00,+32')]); time.sleep(3); ok('关掉就不提醒', len(pushed()) == n2); post('alert', on=True); time.sleep(3); ok('关着时来的，再打开也不补', len(pushed()) == n2, pushed()[n2:])
finally:
    p.terminate(); p.wait(); sim.kill(); sim.wait(); e = open(d + '/err').read(); ok('服务程序没有报内存错误', not e, e); shutil.rmtree(d)
print('失败 %d 项' % bad); sys.exit(bool(bad))
