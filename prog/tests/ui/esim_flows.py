"""The eSIM pages against topflow-linkd with a stand-in card and operator.   esim_flows.py RUNDIR SIM"""
import sys, time, json
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def go(*a):
    for x in a: s.act(x)
def has(sel, t=6): return s.wait(lambda: s.rect(sel), t)
def toast(t, w=8): return s.wait(lambda: t in s.state()['toast'], w)
on = lambda: next((p['iccid'] for p in s.link()['profiles'] if p['enabled']), None)
A, B, T, N = '8986011234567890123', '8985200000000000456', '8901260000000000789', '8944110000000000999'
try:
    s.unlock(); go('sub:settings.html'); s.shot('settings'); go('sub:sim.html'); time.sleep(.5); s.shot('sim'); go('sub:esim.html')
    ok('打开就读卡并列出来', has(f'a[href="act:x:esim:{A}"]', 10) and s.rect(f'a[href="act:x:esim:{B}"]') is not None and s.state()['page'] == 'esim.html'); time.sleep(.5); s.shot('list')
    go('x:reveal'); s.shot('eid')
    go(f'x:esim:{A}'); ok('正在用的没有切换和删除', not s.rect('a[href="act:x:es:on"]') and not s.rect('a[href="act:x:es:del"]') and s.rect('a[href="act:x:es:name"]') is not None); s.shot('one-on')
    go('back', f'x:esim:{B}'); s.shot('one'); go('x:es:on'); ok('切换要点两次', on() == A); s.shot('one-arm'); s.card(busy=6); go('x:es:on'); ok('切换后回到列表看进度', s.state()['page'] == 'esim.html' and has('.bar.go2', 3)); s.shot('switching')
    ok('切换完成有提示', toast('已切换到 旅行用') and on() == B, s.state()); time.sleep(.4); s.shot('switched')
    go(f'x:esim:{T}', 'x:es:name', 'x:zh'); s.type('US 5G'); s.shot('name'); go('x:ok'); ok('重命名', toast('名称已保存') and any(p['nickname'] == 'US 5G' for p in s.link()['profiles']), s.state())
    go(f'x:esim:{T}', 'x:es:del'); ok('删除要点两次', len(s.link()['profiles']) == 3); s.shot('del-arm'); go('x:es:del'); ok('删除', toast('已删除 US 5G') and len(s.link()['profiles']) == 2, s.state())
    # 安装
    go('x:es:add'); time.sleep(.2); go('x:ok'); ok('没填完不给继续', s.state()['page'] == 'input.html'); s.shot('code-bad'); s.type('sm.example.com$GOOD-1'); s.shot('code'); go('x:ok')
    ok('先给看是什么', has('a[href="act:x:es:yes"]', 8)); s.shot('confirm'); go('x:es:yes'); ok('装好有提示', toast('已安装') and has(f'a[href="act:x:esim:{N}"]'), s.state()); time.sleep(.5); s.shot('installed')
    # 通知：发过的、没发出去的，手动发、再发、移除
    go('sub:esimnote.html'); ok('发过的通知有记录', s.wait(lambda: len(s.link()['sent']) == 4, 6) and has(f'a[href="act:x:esmsg:s{s.link()["sent"][0]["id"]}"]') and not s.rect('a[href="act:x:es:sendall"]'), s.link()['sent']); s.shot('notes-sent')
    k = s.link()['sent'][0]['id']; go(f'x:esmsg:s{k}'); s.shot('note-sent'); go('x:es:send'); ok('再发一次', s.state()['page'] == 'esimnote.html' and toast('通知已发送'), s.state())
    s.card(offline=0, receipts=[[60, 0x10, 'deaf.example.com', '8944000000000000001', None], [61, 0x40, 'sm.example.com', B, None], [62, 0x80, 'deaf-notification-server.carrier.example.com', T, None]]); go('back', 'x:es:scan')
    ok('卡里没发出的列出来', s.wait(lambda: s.link()['receipts'] in (2, 3), 6)); go('sub:esimnote.html'); has('a[href="act:x:esmsg:n60"]', 8); s.shot('notes-wait')
    s.wait(lambda: s.link()['receipts'] == 2 and all(x['why'] for x in s.link()['notes']), 12); go('x:es:sendall'); ok('服务器拒收：留在列表并说明', has('a[href="act:x:es:dismiss"]', 10) and s.link()['receipts'] == 2, s.link()['job']); s.shot('notes-failed'); go('x:es:dismiss')
    has('a[href="act:x:es:sendall"]', 6); s.shot('notes-left'); go('x:esmsg:n62'); s.shot('note-failed'); go('x:es:forget'); ok('移除要点两次', s.link()['receipts'] == 2); s.shot('note-arm'); go('x:es:forget'); ok('移除一条', toast('通知已移除') and [x['seq'] for x in s.link()['notes']] == [60], s.state())
    s.card(receipts=[]); go('x:es:sendall'); ok('发完后按钮消失', s.wait(lambda: not s.rect('a[href="act:x:es:sendall"]'), 8)); go('back')
    go('x:es:add'); s.type('sm.example.com$GOOD-1'); go('x:ok'); has('a[href="act:x:es:yes"]', 8); go('x:es:yes'); ok('重复安装说明原因', has('a[href="act:x:es:dismiss"]', 8)); s.shot('failed'); go('x:es:dismiss'); ok('知道了就收起', s.wait(lambda: not s.rect('a[href="act:x:es:dismiss"]'), 4))
    go('x:es:add'); s.type('sm.example.com$GOOD-3'); go('x:ok'); has('a[href="act:x:es:no"]', 8); go('x:es:no'); ok('取消安装', s.wait(lambda: s.link()['job']['state'] == 'cancelled', 5) and has('a[href="act:x:es:add"]'), s.link()['job'])
    go(f'x:esim:{N}', 'x:es:del', 'x:es:del'); s.wait(lambda: len(s.link()['profiles']) == 2, 6); time.sleep(1.2)
    go('x:es:add'); s.type('sm.example.com$CC1$$1'); go('x:ok'); time.sleep(.2); s.shot('cc'); ok('码里写了要确认码就先问', s.state()['page'] == 'input.html'); s.type('1234'); go('x:ok'); ok('带着确认码', has('a[href="act:x:es:yes"]', 8)); go('x:es:no'); time.sleep(1.5)
    go('x:es:add'); s.type('sm.example.com$CC2'); go('x:ok'); ok('后来才知道要确认码', has('a[href="act:x:es:code"]', 8)); s.shot('need-code'); go('x:es:code'); s.type('1234'); go('x:ok'); ok('补上后装好', toast('已安装') and len(s.link()['profiles']) == 3, s.state())
    # 各种情况
    s.card(follow=False, cycle=False); go(f'x:esim:{A}', 'x:es:on', 'x:es:on'); ok('要重新启动时有说明', has('a[href="act:x:es:dismiss"]', 12)); s.shot('reboot'); go('x:es:dismiss'); time.sleep(1.2); ok('列表上方提醒重新启动', s.rect('.alert2') is not None); s.shot('reboot2')
    s.card(follow=True, modem=A); s.card(kind='plain'); go('x:es:scan'); has('.blank', 12); time.sleep(.3); s.shot('ordinary'); s.card(kind='none'); go('x:es:scan'); s.wait(lambda: s.link()['card'] == 'none', 8); time.sleep(1.5); s.shot('none')
    s.card(src='1'); s.act('x:es:scan'); s.wait(lambda: s.link()['card'] == 'builtin', 8); time.sleep(1.5); s.shot('builtin'); s.card(src='0', kind='euicc')
    s.card(chmax=0, freed=1, channels=0, power=[]); go('x:es:scan'); ok('通道占满时给出按钮', has('a[href="act:x:es:power"]', 10)); time.sleep(.3); s.shot('full'); go('x:es:power'); ok('要点两次', not s.card()['power']); s.shot('full-arm'); go('x:es:power'); ok('重新上电后读到', has(f'a[href="act:x:esim:{B}"]', 20) and s.card()['mode'] == 0); s.shot('full-done')
    # 换页后还会提示；服务自己恢复
    go('x:es:scan'); has(f'a[href="act:x:esim:{B}"]', 10); s.card(busy=6); go(f'x:esim:{B}', 'x:es:on', 'x:es:on'); go('back', 'x:sim:0:1'); ok('操作 eSIM 时无法换卡槽', '完成后再切换' in s.state()['toast'], s.state()); ok('离开页面也会提示结果', toast('已切换到 旅行用', 12) and s.state()['page'] == 'sim.html', s.state())
    import subprocess; subprocess.run(['pkill', '-f', run + '/topflow-linkd']); go('sub:esim.html'); time.sleep(1); s.shot('service-down'); ok('服务退出后自动回来', has('a[href="act:x:es:scan"]', 12)); has(f'a[href="act:x:esim:{B}"]', 10); s.shot('back')
    k = s.card(); ok('最多占一个通道、没有乱发', k['channels'] <= 2 and k['mode'] == 0, k['channels'])
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
