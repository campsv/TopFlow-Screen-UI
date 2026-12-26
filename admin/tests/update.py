"""网页更新，从头到尾：真的 linkd、真的 install.sh 和 update.sh，屏幕程序是个替身。update.py 电脑版linkd [截图目录]
PART=收坏退断网 里的几个字：只做这几段（各开各的网络时可以同时跑）
BUSYBOX=busybox 的路径：脚本里的 tar、wget 等都用它，和设备上一样"""
import http.client, io, json, os, shutil, signal, subprocess, sys, tarfile, tempfile, threading, time
from sim import R, C, L, P, Sim
LINKD, OUT, bad = os.path.abspath(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else '', 0
T = tempfile.mkdtemp(prefix='tfup-'); PART = os.environ.get('PART', '收坏退断网'); DEV, DATA = T + '/dev', T + '/data'; API = f'http://127.0.0.1:{P}'
STUB = r'''
#include <arpa/inet.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int c, char **v) { char p[600]; ssize_t n = readlink("/proc/self/exe", p, 500);
  if (c > 1 && !strcmp(v[1], "--check")) return CHECK;
  if (DIE) return 1;
  p[n] = 0; strcpy(strrchr(p, '/'), "/topflow-linkd"); signal(SIGCHLD, SIG_IGN);
  for (;; sleep(4)) { struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) }; int s = socket(AF_INET, SOCK_STREAM, 0), up = !connect(s, (void *)&a, sizeof a);
    close(s); if (!up && !fork()) { signal(SIGCHLD, SIG_DFL); setsid(); execl(p, p, (char *)0); _exit(1); } } }
'''
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:600], flush=True)
def put(p, s, x=0):
    os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(s if isinstance(s, bytes) else s.encode()); x and os.chmod(p, 0o755)
def stub(name, check=0, die=0):
    put(T + '/s.c', STUB); subprocess.run(['cc', f'-DCHECK={check}', f'-DDIE={die}', f'-DPORT={P}', '-o', T + '/' + name, T + '/s.c'], check=True); return open(T + '/' + name, 'rb').read()
raw = open(LINKD, 'rb').read(); LV, AV = [open(R + f).read().split(f'define {k} "')[1].split('"')[0] for f, k in (('/link/src/version.h', 'LINK_VERSION'), ('/link/src/admin.h', 'ADMIN_VERSION'))]
def link(v): assert len(v) == len(LV); return raw.replace(b'\0' + LV.encode() + b'\0', b'\0' + v.encode() + b'\0').replace(b'topflow-linkd ' + LV.encode(), b'topflow-linkd ' + v.encode())
def tree(v, lv, screen, linkd=None, mark=None, old=False):
    d = f'{T}/pk/topflow-screen-{v}'; shutil.rmtree(d, ignore_errors=True); os.makedirs(d); shutil.copytree(R + '/pack/topflow_ui', d + '/topflow_ui', dirs_exist_ok=True)
    for f in ('install.sh', 'restore.sh', 'common.sh'): shutil.copy(f'{R}/pack/{f}', d)
    if old: put(d + '/common.sh', open(d + '/common.sh').read().replace('keep_now', 'k_n'))
    shutil.copytree(R + '/admin/www', d + '/topflow_ui/admin', dirs_exist_ok=True); put(d + '/topflow_ui/admin/mark', mark or v); put(d + '/topflow_ui/scripts/mark', mark or v)
    put(d + '/topflow_ui/proxy/mihomo', 'mihomo ' + v, 1); put(d + '/topflow_ui/proxy/rules/r.txt', 'rules ' + v); put(d + '/ui/00-home.html', v); put(d + '/zwrt-devui', screen, 1); put(d + '/topflow-linkd', linkd or link(lv), 1)
    put(d + '/ui/pad', os.urandom(1200000)); return d
def pack(d, gz=True, extra=None):
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode='w:gz' if gz else 'w', format=tarfile.GNU_FORMAT) as t: t.add(d, os.path.basename(d)); extra and extra(t, os.path.basename(d))
    return b.getvalue()
def call(m, path, body=None, h={}, port=P):
    c = http.client.HTTPConnection('127.0.0.1', port, timeout=40)
    try:
        c.request(m, path, body if isinstance(body, bytes) else json.dumps(body) if body is not None else None, h); r = c.getresponse(); s = r.read()
        return r.status, json.loads(s) if s[:1] == b'{' else s
    except (OSError, http.client.HTTPException) as e: return 0, str(e)
    finally: c.close()
def wait(most=120):
    seen, end = [], time.time() + most
    while time.time() < end:
        s, j = call('GET', '/admin/update')
        if s == 200:
            if j['job']['state'] != 'running': return j, seen
            if j['job']['text'] not in seen: seen.append(j['job']['text'])
        time.sleep(.3)
    return {'job': {'state': '等不到'}}, seen
def send(b): s, j = call('POST', '/admin/update/package', b); return (s, j) if s != 200 else (s, wait()[0])
def do(what, to): return call('POST', '/admin/update', {'do': what, 'to': to})
def rd(p):
    try: return open(p).read().strip()
    except OSError: return ''
def look(): return dict(ui=rd(DEV + '/ui/00-home.html'), admin=rd(DATA + '/admin/mark'), scripts=rd(DATA + '/scripts/mark'), mihomo=rd(DATA + '/proxy/mihomo'), rules=rd(DATA + '/proxy/rules/r.txt'), link=(call('GET', '/version')[1] or {}).get('version') if call('GET', '/version')[0] == 200 else None)
def like(v, lv): return dict(ui=v, admin=v, scripts=v, mihomo='mihomo ' + v, rules='rules ' + v, link=lv)
def init(stop):                                          # what procd does: the screen program is started again when it ends
    while not stop.is_set():
        p = subprocess.Popen([DEV + '/zwrt-devui'], env=ENV, cwd=T, stdout=LOG, stderr=LOG, start_new_session=True)
        while p.poll() is None and not stop.is_set(): time.sleep(.1)
        if p.poll() is None: p.kill(); p.wait()
        time.sleep(1)

good = stub('good'); A, B = LV, LV[:-1] + ('8' if LV[-1] != '8' else '7')
LOG = open(T + '/log', 'w'); bb = T + '/bb'
if os.environ.get('BUSYBOX'):
    os.makedirs(bb)
    for a in 'sh tar wget awk sed grep head tail cp mv rm ln mkdir chmod cat du df cut date sleep sync touch dirname basename readlink pidof kill sort tr'.split(): os.symlink(os.environ['BUSYBOX'], f'{bb}/{a}')
with Sim(LINKD) as port:
    # Sim starts a linkd of its own: ours takes its place
    subprocess.run(['pkill', '-x', '-f', LINKD]); time.sleep(.5)
    card = [d for d in os.listdir(tempfile.gettempdir()) if d.startswith('tfadmin-')]; card = max((tempfile.gettempdir() + '/' + d for d in card), key=os.path.getmtime)
    ENV = dict(os.environ, PATH=(bb + ':' if os.path.isdir(bb) else '') + os.environ['PATH'], no_proxy='127.0.0.1', NO_PROXY='127.0.0.1', DEVUI_DIR=DEV, TOPFLOW_UI_DIR=DATA, TOPFLOW_API=API, TF_LINK_WAIT='25', SIM_ALL_L3='1', LINK_LAN_ALL='1', LINK_PORT=str(P), LINK_DATAD=str(C), LINK_DATAD_LAN=str(L), LINK_QMI_DIR=card + '/card', LINK_DIR=card + '/card', LINK_CURL=R + '/link/tests/fake_curl.py', LINK_QUICK='4', LINK_HOME=DATA, LINK_MWAN3=card + '/mwan3', ADMIN_CURL=R + '/admin/tests/fake_web.py', ADMIN_WWW=DATA + '/admin')
    for k in ('http_proxy', 'HTTP_PROXY'): ENV.pop(k, None)
    put(DEV + '/zwrt-devui', good, 1); put(DEV + '/ui/00-home.html', '原厂'); put(DEV + '/ui/.lockpin', '1234'); stop = threading.Event(); th = threading.Thread(target=init, args=(stop,)); th.start(); time.sleep(1)
    try:
        # 第一次用数据线装 7.20，再从网页装 7.21
        d0 = tree('7.20', A, good); r = subprocess.run(['sh', d0 + '/install.sh'], env=ENV, capture_output=True, text=True); ok('数据线安装', r.returncode == 0, r.stdout + r.stderr); time.sleep(3)
        ok('从原厂界面装的，没有上一版可退', not os.path.exists(DATA + '/update/prev')); ok('装的是 7.20', look() == like('7.20', A), look())
        s, j = call('GET', '/admin/update'); ok('版本认得出', s == 200 and j['version'] == '7.20' and 'prev' not in j, j)
        put(DATA + '/config.json', '{"mine":1}'); put(DATA + '/proxy/proxy.json.keep', 'x'); n1 = tree('7.21', B, good); g1 = pack(n1)
        if '收' in PART:
            # 不该收的
            for n, b in (('不是压缩包', b'x' * 1200000), ('只有一半', g1[:len(g1) // 2]), ('太小', b'x' * 100), ('源码包', pack(shutil.copytree(n1, T + '/pk/topflow-screen-7.21-source'))), ('太旧', pack(tree('7.10', B, good, old=True))), ('缺文件', pack((lambda d: (os.remove(d + '/install.sh'), d)[1])(tree('7.22', B, good)))), ('程序跑不了', pack(tree('7.23', B, good, linkd=b'\x7fELFnot')))):
                s, j = send(b); ok('不收：' + n, s == 400 or s == 200 and j['job']['state'] == 'failed' and j['job']['text'], (s, j)); print('     ', j)
            s, j = call('POST', '/admin/update/package', b'x' * (201 << 20)); ok('不收：太大，传到一半就拒绝，也说得出原因', s == 413 and '文件过大' in str(j), (s, j))
            def evil(name, kind=None, to=''):
                def f(t, top):
                    i = tarfile.TarInfo(name.replace('TOP', top)); i.size = 0
                    if kind: i.type = kind; i.linkname = to
                    t.addfile(i)
                return f
            for n, e in (('往外走的路径', evil('TOP/../../evil')), ('从根开始的路径', evil('/tmp/tf-evil')), ('软链接', evil('TOP/l', tarfile.SYMTYPE, '/etc')), ('硬链接', evil('TOP/h', tarfile.LNKTYPE, '/etc/passwd')), ('设备文件', evil('TOP/c', tarfile.CHRTYPE)), ('第二个文件夹', evil('other/x'))):
                s, j = send(pack(n1, extra=e)); ok('不收：' + n, s == 200 and j['job']['state'] == 'failed' and not os.path.exists(DATA + '/update/new'), (s, j))
            ok('没有文件跑到外面', not os.path.exists('/tmp/tf-evil') and not os.path.exists(DATA + '/evil') and not os.path.exists(DATA + '/update/evil'))
            c = http.client.HTTPConnection('127.0.0.1', P); c.putrequest('POST', '/admin/update/package'); c.putheader('content-length', str(len(g1))); c.endheaders(); c.send(g1[:900000]); time.sleep(.5)
            s, j = call('POST', '/admin/update/package', g1); ok('同时只收一个', s in (409, 0), (s, j)); c.close(); time.sleep(1); ok('传到一半断开，不留东西', not os.path.exists(DATA + '/update/pkg.part') and not os.path.exists(DATA + '/update/pkg'))
            ok('什么都没换', look() == like('7.20', A), look()); s, j = do('install', '7.21'); ok('没有安装包无法装', s == 409, j); s, j = do('back', '7.19'); ok('没有上一版无法退', s == 409, j)
        # 正常更新
        s, j = send(g1); ok('收下 7.21', s == 200 and j['job']['state'] == 'ready' and j['job']['to'] == '7.21', j); s, j = do('install', '7.99'); ok('要装的和传的不一样，不装', s == 409, j)
        t0 = time.time(); s, j = do('install', '7.21'); ok('开始安装', s == 200 and j.get('ok'), (s, j, time.time() - t0)); s, x = do('install', '7.21'); ok('无法同时装两次', s in (409, 0), (s, x)); j, seen = wait(); print('      经过', seen); time.sleep(1)
        ok('装好了', j['job']['state'] == 'done' and j['version'] == '7.21' and j['prev']['version'] == '7.20', j); ok('全换成 7.21', look() == like('7.21', B), look()); ok('设置和锁屏密码还在', rd(DATA + '/config.json') == '{"mine":1}' and rd(DEV + '/ui/.lockpin') == '1234')
        ok('先存了一份设置', bool(os.listdir(DATA + '/backups')) if os.path.isdir(DATA + '/backups') else False)
        if '坏' in PART:
            # 装坏的：都要自己换回 7.21，上一版还是 7.20
            half = f'#!/bin/sh\n[ "$1" = --version ] && echo "topflow-linkd 9.9.9"\nexit 0\n'.encode()
            for n, d, state in (('屏幕程序自检不过', tree('8.30', A, stub('chk', check=1)), 'failed'), ('屏幕程序起不来', tree('8.31', A, stub('die', die=1)), 'undone'), ('服务起不来', tree('8.32', A, good, linkd=half), 'undone')):
                s, j = send(pack(d)); ok(n + '：收下', s == 200 and j['job']['state'] == 'ready', j); do('install', os.path.basename(d)[15:]); j, seen = wait(); time.sleep(1); ok(n + '：换回了', j['job']['state'] == state and j['version'] == '7.21' and j['prev']['version'] == '7.20' and j.get('log'), j); ok(n + '：还是 7.21', look() == like('7.21', B), look()); print('     ', j['job'].get('text'), seen)
            do('drop', ''); ok('结果可以收起', call('GET', '/admin/update')[1]['job']['state'] == '')
        if '退' in PART:
            # 退回，再换回来
            s, j = do('back', '7.20'); j, seen = wait(); time.sleep(1); ok('退回 7.20', j['job']['state'] == 'done' and j['version'] == '7.20' and j['prev']['version'] == '7.21', j); ok('全是 7.20', look() == like('7.20', A), look()); print('      经过', seen)
            s, j = do('back', '7.21'); j, seen = wait(); time.sleep(1); ok('再换回 7.21', j['job']['state'] == 'done' and look() == like('7.21', B), (j, look()))
        if '断' in PART:
            # 装到一半断电：全部停掉再开机
            s, j = send(pack(tree('7.40', A, good))); do('install', '7.40')
            for _ in range(200):
                if 'state=running' in rd(DATA + '/update/state') and rd(DATA + '/update/step') == '正在重新启动屏幕': break
                time.sleep(.05)
            pid = int(rd(DATA + '/update/state').split('pid=')[1].split()[0]); os.killpg(pid, signal.SIGKILL); subprocess.run(['pkill', '-f', DEV + '/']); time.sleep(9); j, _ = wait(); ok('断电后说得清', j['job']['state'] == 'broken' and j['prev']['version'] == '7.21', j)
            s, j = do('back', '7.21'); j, _ = wait(); time.sleep(1); ok('断电后能退回 7.21', j['job']['state'] == 'done' and look() == like('7.21', B), (j, look()))
        if OUT and '网' in PART:                                          # 网页：选文件、传、装、退回
            from playwright.sync_api import sync_playwright
            os.makedirs(OUT, exist_ok=True); f = T + '/topflow-screen-7.50.tar.gz'; put(f, pack(tree('7.50', A, good))); junk = T + '/photo.tar'; put(junk, b'x' * 1500000)
            with sync_playwright() as p:
                b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); g = b.new_context(viewport={'width': 1280, 'height': 860}, locale='zh-CN').new_page(); er = []; g.on('pageerror', lambda e: er.append(str(e)))
                g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'{API}/admin/#/update'); g.wait_for_selector('[data-a=uppick]'); shot = lambda n: g.screenshot(path=f'{OUT}/up-{n}.jpg', type='jpeg'); shot('1')
                def pick(x):
                    with g.expect_file_chooser() as c: g.click('[data-a=uppick]')
                    ok('选择框在网页里（不在的话 Safari 选完没有反应）', g.evaluate("!!document.querySelector('input#pick[type=file]')"))
                    c.value.set_files(x)
                src = T + '/topflow-screen-7.50-source.tar.gz'; shutil.copy(f, src); pick(src); g.wait_for_selector('text=未上传'); g.wait_for_timeout(6000); ok('没传的原因一直留在页面上', '源码包' in g.inner_text('main')); shot('0'); g.click('[data-a=uperr]'); g.wait_for_timeout(300); ok('看过就收走', '未上传' not in g.inner_text('main'))
                pick(junk); g.wait_for_selector('text=此安装包不可用'); shot('2'); g.click('[data-a=updrop]'); g.wait_for_timeout(800)
                pick(f); g.wait_for_selector('[role=dialog]', timeout=30000); shot('3'); g.click('[role=dialog] [type=submit]'); g.wait_for_timeout(2500); shot('4'); g.wait_for_selector('text=安装完成 7.50', timeout=90000); g.wait_for_timeout(1500); shot('5'); ok('网页上装好 7.50', '当前版本 7.50' in g.inner_text('body'))
                g.click('[data-a=upback]'); g.wait_for_selector('[role=dialog]'); shot('6'); g.click('[role=dialog] [type=submit]'); g.wait_for_selector('text=已回退 7.21', timeout=90000); g.wait_for_timeout(1500); g.set_viewport_size({'width': 390, 'height': 844}); g.wait_for_timeout(500); shot('7'); ok('网页上退回 7.21', look() == like('7.21', B), look()); ok('网页没有报错', not er, er); b.close()
        if os.environ.get('OLD'):                        # OLD=没有网页更新的旧版 linkd：装上新版再退回它
            o = tree('7.05', A, good, linkd=open(os.environ['OLD'], 'rb').read()); os.remove(o + '/topflow_ui/scripts/update.sh')
            r = subprocess.run(['sh', o + '/install.sh'], env=ENV, capture_output=True, text=True); r = subprocess.run(['sh', d0 + '/install.sh'], env=ENV, capture_output=True, text=True); time.sleep(1)
            j = call('GET', '/admin/update')[1]; ok('上一版是旧版，说得出它无法网页更新', j['prev'].get('version') == '7.05' and j['prev']['web'] is False, j); do('back', '7.05')
            for _ in range(90):
                time.sleep(1)
                if call('GET', '/admin/update')[0] == 404: break
            for _ in range(60):
                time.sleep(1)
                if 'state=done' in rd(DATA + '/update/state'): break
            ok('退回旧版', call('GET', '/admin/update')[0] == 404 and 'state=done' in rd(DATA + '/update/state') and look()['ui'] == '7.05' and rd(DATA + '/version') == '7.05', (look(), rd(DATA + '/update/state')))
    finally:
        stop.set(); th.join(); subprocess.run(['pkill', '-f', DEV + '/']); time.sleep(.5)
if bad: print(open(T + '/log').read()[-1500:])
shutil.rmtree(T, ignore_errors=True); print('失败', bad); sys.exit(bool(bad))
