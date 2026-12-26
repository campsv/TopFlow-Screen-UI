"""屏幕“检修”里的“阻止系统更新”。   fota_flows.py RUNDIR SIM"""
import os, shutil, sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
import simctl; from simctl import Sim, ROOT
run, binary = sys.argv[1], sys.argv[2]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
real = simctl.subprocess.Popen
def popen(c, **k):          # 服务启动前放好模拟脚本
    if c[0].endswith('/zwrt-devui'): os.makedirs(run + '/scripts'); shutil.copy(os.path.dirname(ROOT) + '/link/tests/fake_fota.sh', run + '/scripts/fota.sh')
    return real(c, **k)
simctl.subprocess.Popen = popen
s = Sim(run, binary=binary); log = lambda: open(run + '/fota.log').read().split(); toast = lambda t, w=8: s.wait(lambda: t in s.state()['toast'], w)
try:
    s.unlock(); s.wait(lambda: s.link('/dev').get('fota'), 25); s.act('sub:settings.html'); s.act('sub:maint.html'); time.sleep(4)
    ok('装好就是打开的', s.wait(lambda: s.rect('a[href="act:x:fota"] .sw.on'), 8), s.link('/dev').get('fota')); s.act('x:fota'); ok('关闭要点两次', toast('再次轻点允许') and log()[-1] == 'on', s.state()); s.shot('fota-ask')
    s.act('x:fota'); ok('允许', toast('已允许系统更新') and log()[-1] == 'off', (s.state(), log())); time.sleep(4.5); s.shot('fota-off')
    s.act('x:fota'); ok('再阻止，点一次', toast('已阻止系统更新') and log()[-1] == 'on', (s.state(), log())); time.sleep(4.5); s.shot('fota-on')
finally: s.close() if hasattr(s, 'close') else s.p.kill()
print('失败', bad); sys.exit(bool(bad))
