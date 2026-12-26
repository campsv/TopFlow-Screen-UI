#!/usr/bin/env python3
"""阻止中兴系统更新：scripts/fota.sh 对着模拟的 uci 和 ubus，再由 linkd 自己运行一遍，最后 restore.sh 里的那一行。不碰这台电脑的 /etc/hosts 和 /cache。
fota_lab.py 电脑版linkd [运行脚本的 sh，默认 dash；例如 "busybox ash"]"""
import json, os, shlex, shutil, subprocess, sys, tempfile, time, urllib.request, urllib.error
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = sys.argv[1]; SH = shlex.split(sys.argv[2] if len(sys.argv) > 2 else 'dash'); PACK = HERE + '/../../pack'; DP, LP = 29860, 29870; bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:700], flush=True)
T = tempfile.mkdtemp(); os.makedirs(T + '/bin'); os.makedirs(T + '/cache'); os.makedirs(T + '/home'); shutil.copytree(PACK + '/topflow_ui/scripts', T + '/home/scripts')
FAKE = f'''#!{sys.executable}
import json, os, sys
F = '{T}/uci.json'; D = json.load(open(F)); a = [x for x in sys.argv[1:] if x != '-q']; open('{T}/log', 'a').write(' '.join([os.path.basename(sys.argv[0])] + a) + '\\n')
def end(c=0): json.dump(D, open(F + '.n', 'w')); os.rename(F + '.n', F); sys.exit(c)
if sys.argv[0].endswith('uci'):
    if D.get('none'): sys.exit(1)
    if a[0] == 'commit': end()
    k, _, v = a[1].partition('='); k = k.split('.')[2:]
    if a[0] == 'get':
        if not k: print('dm_update'); sys.exit(0)
        if k[0] not in D['v']: sys.exit(1)
        print(D['v'][k[0]]); sys.exit(0)
    if D.get('stuck') == k[0]: end()
    if a[0] == 'set': D['v'][k[0]] = v
    if a[0] == 'delete': D['v'].pop(k[0], None)
    end()
while a and a[0] != 'call': a.pop(0)
m, p = a[2], json.loads(a[3])
if a[1] != 'zwrt_zte_dm' or m not in ('get_update_info', 'cancel_download', 'set_update_mode'): sys.exit(3)
if m == 'get_update_info': print(json.dumps({{'current_upgrade_state': D['state'], 'x': '1'}}, indent=1))
if m == 'set_update_mode' and not D.get('deaf'): D['v'].update(p)
end()
'''
for n in ('uci', 'ubus'): open(f'{T}/bin/{n}', 'w').write(FAKE); os.chmod(f'{T}/bin/{n}', 0o755)
STOCK = '127.0.0.1 localhost OpenWrt\n\n::1     localhost ip6-localhost\n10.0.0.2 nas.lan'      # 最后一行没有换行
def fresh(v=None, **k):
    json.dump(dict({'v': v if v is not None else {'dm_update_mode': '1', 'dm_update_roam_permission': '0', 'dm_install_time': '02:00-05:00', 'dm_update_result': '0'}, 'state': 'fota_idle'}, **k), open(T + '/uci.json', 'w'))
    open(T + '/hosts', 'w').write(STOCK); open(T + '/log', 'w').close()
    for f in ('/home/fota.old', '/busy'):
        if os.path.exists(T + f): os.remove(T + f)
    for f in os.listdir(T + '/cache'): os.remove(T + '/cache/' + f)
env = dict(os.environ, PATH=T + '/bin:' + os.environ['PATH'], TOPFLOW_UI_DIR=T + '/home', FOTA_HOSTS=T + '/hosts', FOTA_CACHE=T + '/cache', FOTA_BUSY=T + '/busy')
def run(w):
    r = subprocess.run(SH + [T + '/home/scripts/fota.sh', w], env=env, capture_output=True, text=True); j = json.loads(r.stdout)
    if r.stderr: ok('脚本没有报错 ' + w, 0, r.stderr)
    return j.get('data') or j
U = lambda: json.load(open(T + '/uci.json')); V = lambda: U()['v']; H = lambda: open(T + '/hosts').read(); put = lambda **k: json.dump(dict(U(), **k), open(T + '/uci.json', 'w')); log = lambda: open(T + '/log').read()
full = lambda s: s['mode'] and s['poll'] and s['hosts']
was = None
fresh(); was = V(); s = run('state'); ok('只看时什么都不改', not full(s) and V() == was and H() == STOCK and 'set' not in log().replace('get_', ''), (s, log()))
s = run('on'); ok('阻止', full(s) and V()['dm_update_mode'] == '0' and V()['TURNOFFPOLLING'] == '1', (s, V()))
ok('漫游许可、安装时间不变', V()['dm_update_roam_permission'] == '0' and V()['dm_install_time'] == '02:00-05:00', V())
ok('名字指到无效地址，原来的行都在', H().startswith(STOCK + '\n') and '255.255.255.255 dmcn.ztems.com # topflow-fota\n' in H() and '::ffff:255.255.255.255 dl14.ztems.com # topflow-fota\n' in H() and oct(os.stat(T + '/hosts').st_mode)[-3:] == '644', H())
h = H(); open(T + '/log', 'w').close(); s = run('on'); ok('再运行一次不重复、不写', full(s) and H() == h and ' set ' not in log() and 'commit' not in log() and 'set_update_mode' not in log(), log())
put(v=dict(V(), dm_update_mode='1')); os.system(f"sed -i 3,9d {T}/hosts"); s = run('on'); ok('原厂后台打开后又关掉，缺的行补齐', full(s) and V()['dm_update_mode'] == '0', (s, H()))
s = run('off'); ok('换回原样', V() == was and not s['hosts'] and not os.path.exists(T + '/home/fota.old'), (V(), was))
fresh(); run('on'); run('off'); ok('hosts 换回原样', H() == STOCK + '\n' or H() == STOCK, H())
s = run('off'); ok('没阻止过时换回，什么都不变', V() == was, V())
fresh({'dm_update_mode': '0', 'TURNOFFPOLLING': '0'}); run('on'); ok('原来就关着的', V()['TURNOFFPOLLING'] == '1'); run('off'); ok('换回后仍然关着', V() == {'dm_update_mode': '0', 'TURNOFFPOLLING': '0'}, V())
fresh(deaf=1); s = run('on'); ok('原厂接口没反应，直接改设置', full(s), s)
fresh(stuck='TURNOFFPOLLING'); s = run('on'); ok('有一项改不了，如实说', s['mode'] and s['hosts'] and not s['poll'], s)
fresh(); [open(f'{T}/cache/{f}', 'w').write('x') for f in ('delta.package', 'delta.sign', 'other')]; s = run('on'); ok('没装的更新包删掉，别的文件不动', s['removed'] == 2 and not s['package'] and os.listdir(T + '/cache') == ['other'] and 'cancel_download' in log(), (s, os.listdir(T + '/cache')))
fresh(state='fota_upgrade'); open(T + '/cache/delta.package', 'w'); s = run('on'); ok('正在安装的不动', s['installing'] and s['package'] and s['removed'] == 0 and 'cancel_download' not in log(), s)
fresh(); open(T + '/busy', 'w'); open(T + '/cache/delta.package', 'w'); s = run('on'); ok('有安装标记的不动', s['installing'] and s['package'], s)
fresh(none=1); s = run('on'); ok('没有这项服务的系统：不动 hosts', s['ok'] is False and H() == STOCK, s)
# linkd
def http(path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{LP}{path}', None if body is None else json.dumps(body).encode()), timeout=20) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
def until(f, t=15):
    e = time.time() + t
    while time.time() < e:
        try:
            if f(): return True
        except Exception: pass
        time.sleep(.2)
    return False
fresh(); os.makedirs(T + '/dev'); sim = subprocess.Popen([sys.executable, HERE + '/sim_card.py', T + '/dev', str(DP)]); time.sleep(1)
lenv = dict(env, LINK_QMI_DIR=T + '/dev', LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_DIR=T + '/dev', LINK_QUICK='1', LINK_LAN_ALL='1', LINK_HOME=T + '/home', LINK_SHARE_PORT='29880', LINK_MWAN3='/bin/true')
def start(): return subprocess.Popen([BIN, str(LP)], env=lenv, stderr=open(T + '/err', 'a'))
F = lambda: http('/dev')[1].get('fota')
conf = lambda: open(T + '/home/topflow.conf').read()
try:
    p = start(); ok('装好就阻止，不用设置', until(lambda: F() == {'block': True, 'ok': True, 'installing': False, 'package': False}) and V()['dm_update_mode'] == '0' and 'dmcn' in H(), F())
    open(T + '/cache/delta.package', 'w'); ok('更新包一出现就删掉', until(lambda: not os.path.exists(T + '/cache/delta.package'), 8)); ok('记录里写明', until(lambda: '已删除中兴系统更新包' in json.dumps(http('/dev/log')[1], ensure_ascii=False), 4), http('/dev/log'))
    r = http('/dev/fota', {'on': False}); ok('允许更新，换回原样', r[0] == 200 and V() == was and 'dmcn' not in H() and F()['block'] is False and 'fota=0' in conf(), (r, V()))
    p.terminate(); p.wait(); p = start(); until(lambda: F()); time.sleep(2.5); ok('重新启动后仍是允许', F()['block'] is False and V() == was and 'dmcn' not in H(), F())
    open(T + '/cache/delta.package', 'w'); time.sleep(3); ok('允许时不删更新包', os.path.exists(T + '/cache/delta.package'))
    r = http('/dev/fota', {'on': True}); ok('再阻止', r[0] == 200 and F()['ok'] and not F()['package'], (r, F()))
    p.terminate(); p.wait(); put(v=dict(was)); p = start(); ok('重新启动后仍阻止，被改回的也再关掉', until(lambda: F() and F()['ok']) and V()['dm_update_mode'] == '0', F())
    ok('内容不对的不收', http('/dev/fota', {'on': 'x'})[0] == 404)
    p.terminate(); p.wait()
    line = next(l for l in open(PACK + '/restore.sh') if 'fota.sh' in l); subprocess.run(SH + ['-c', line], env=dict(env, DATA=T + '/home', TOPFLOW_UI_DIR='')); ok('restore.sh 一并撤掉', V() == was and 'dmcn' not in H(), (line, V()))
    put(none=1); p = start(); until(lambda: http('/dev')[0] == 200); time.sleep(2); ok('没有这项服务时不显示开关', F() is None and http('/dev/fota', {'on': True})[0] == 409, F())
    p.terminate(); p.wait()
    e = open(T + '/err').read(); ok('服务程序没有报内存错误', 'Sanitizer' not in e and 'runtime error' not in e, e)
finally:
    p.kill(); sim.kill(); shutil.rmtree(T)
print('失败', bad); sys.exit(bool(bad))
