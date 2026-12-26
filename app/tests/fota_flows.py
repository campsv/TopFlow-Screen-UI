"""App“关于本机”里的“阻止系统更新”。   fota_flows.py RUNDIR WWW LINKD"""
import shutil, sys; sys.path.insert(0, __file__.rsplit('/', 1)[0])
from phone import *
run, www, linkd = sys.argv[1:4]; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:700], flush=True)
real = subprocess.Popen
def popen(c, **k):          # 服务启动前放好模拟脚本
    if c == [linkd]: os.makedirs(run + '/scripts'); shutil.copy(ROOT + '/link/tests/fake_fota.sh', run + '/scripts/fota.sh')
    return real(c, **k)
subprocess.Popen = popen
p = Phone(run, www, linkd); log = lambda: open(run + '/fota.log').read().split(); on = lambda: p.page.locator('[data-a="fota"]').get_attribute('aria-checked')
p.login(); p.until(lambda: p.lnk().get('fota'), 15); p.tap('tab:more'); p.tap('go:about'); ok('装好就是打开的', p.has('[data-a="fota"]') and on() == 'true' and 'TopFlow 更新不受影响' in p.text(), p.text()); p.shot('fota-on')
p.tap('fota'); ok('关闭前先问', p.has('.sheet') and '可能被移除' in p.page.locator('.sheet').inner_text()); p.shot('fota-ask'); p.yes(); ok('允许', p.until(lambda: on() == 'false') and log()[-1] == 'off', log()); p.shot('fota-off')
p.page.wait_for_timeout(2500); p.tap('fota'); ok('再阻止', p.until(lambda: on() == 'true') and log()[-1] == 'on', log())
ok('页面没有报错', not p.errors, p.errors); p.close() if hasattr(p, 'close') else [x.terminate() for x in p.procs]
print('失败', bad); sys.exit(bool(bad))
