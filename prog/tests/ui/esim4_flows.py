"""eSIM of cards 2 and 3 on the screen, with a stand-in card behind each 4G module.   esim4_flows.py RUNDIR SIM"""
import json, sys, time, urllib.parse, urllib.request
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
def card(l, **k): return json.loads(urllib.request.urlopen(f'http://127.0.0.1:{s.card_port}/test4/{l - 1}/' + urllib.parse.quote(json.dumps(k)), timeout=5).read())
st = lambda l: s.link('/esim?line=' + ('5G', '4G1', '4G2')[l - 1])
row = lambda i: f'a[href="act:x:esim:{i}"]'
A, M2, X2, M3, X3 = '8986011234567890123', '8986021234567890124', '8985200000000000222', '8986031234567890125', '8985200000000000333'
try:
    s.unlock(); go('sub:settings.html', 'sub:sim.html', 'sub:esim.html'); ok('打开时是卡 1', has(row(A), 10) and s.rect('a[href="act:x:esl:1"]') is not None); time.sleep(.4); s.shot('e4-card1')
    go('x:esl:1'); ok('卡 2 打开就读', has(row(M2), 10) and s.rect(row(X2)) is not None and not s.rect(row(A))); time.sleep(.4); s.shot('e4-card2')
    go('x:esl:2'); ok('卡 3 打开就读', has(row(X3), 10) and not s.rect(row(X2))); time.sleep(.4); s.shot('e4-card3'); go('x:esl:1'); has(row(X2))
    go('x:esim:' + X2); s.shot('e4-one'); go('x:es:on'); ok('切换要点两次，写明卡 2', '卡 2 将断开约 30 秒' in s.state()['toast'] and st(2)['profiles'][0]['enabled'], s.state()['toast']); s.shot('e4-arm'); card(2, busy=6); go('x:es:on'); ok('进度', has('.bar.go2', 3)); s.shot('e4-switching')
    go('x:esl:0'); ok('看别的卡时写明是卡 2 在操作', has(row(A)) and has('.bar.go2', 3)); s.shot('e4-other'); ok('提示写明卡 2', toast('卡 2 已切换到 Asia Data', 12) and card(2)['modem'] == X2, s.state()); ok('卡 1 没有动', st(1)['profiles'][0]['enabled'] and card(3)['modem'] == M3)
    go('x:esl:1'); has(row(M2)); go('x:es:add'); time.sleep(.2); s.shot('e4-code'); s.type('sm.example.com$GOOD-1'); go('x:ok'); ok('下载先给看是什么', has('a[href="act:x:es:yes"]', 8)); s.shot('e4-confirm'); go('x:es:yes'); ok('装到卡 2', toast('已安装') and len(st(2)['profiles']) == 3 and len(st(1)['profiles']) == 3 and len(st(3)['profiles']) == 3, s.state()); time.sleep(.4); s.shot('e4-installed')
    N = '8944110000000000999'; go('x:esim:' + N, 'x:es:del'); ok('删除要点两次', len(st(2)['profiles']) == 3 and '无法撤销' in s.state()['toast']); s.shot('e4-del'); go('x:es:del'); ok('删除', toast('已删除') and len(st(2)['profiles']) == 2, s.state())
    go('sub:esimnote.html'); ok('卡 2 的通知', s.wait(lambda: len(st(2)['sent']) == 4) and has('a[href^="act:x:esmsg:s"]')); time.sleep(.4); s.shot('e4-notes'); go('x:esl:2'); ok('卡 3 没有通知', has('.blank')); time.sleep(.4); s.shot('e4-notes3'); go('back')
    card(3, src='1'); has(row(X3)); go('x:es:scan'); ok('内置卡：不读，写明卡 3', s.wait(lambda: st(3)['card'] == 'builtin')); time.sleep(1.5); s.shot('e4-builtin'); card(3, src='0', kind='plain'); go('x:es:scan'); s.wait(lambda: st(3)['card'] == 'ordinary'); time.sleep(1.5); s.shot('e4-ordinary'); card(3, kind='none'); go('x:es:scan'); s.wait(lambda: st(3)['card'] == 'none'); time.sleep(1.5); s.shot('e4-none')
    if s.rect('a[href="act:x:es:dismiss"]'): go('x:es:dismiss'); time.sleep(1); s.shot('e4-none2')
    card(3, kind='euicc', csim='refused', ccho='refused'); has('a[href="act:x:es:scan"]'); go('x:es:scan'); ok('模块拒绝时说明', has('a[href="act:x:es:dismiss"]', 8) and '模块拒绝' in st(3)['message'], st(3)); time.sleep(.4); s.shot('e4-refused'); go('x:es:dismiss'); time.sleep(1.2); s.shot('e4-refused2'); card(3, csim='ok', ccho='ok')
    card(2, chmax=0, channels=0, ccho='refused'); go('x:esl:1'); has(row(X2)); time.sleep(5); go('x:es:scan'); ok('卡 2 占满', has('a[href="act:x:es:power"]', 10)); time.sleep(.3); s.shot('e4-full'); go('x:es:power'); ok('写明卡 2', '卡 2 将断开' in s.state()['toast'], s.state()['toast']); card(2, chmax=3, ccho='ok'); go('x:es:power'); ok('重新上电后读到', has(row(X2), 15) and card(2)['power'] == ['0', '1'], card(2)['power'])
    card(2, busy=8); go('x:esim:' + M2, 'x:es:on', 'x:es:on', 'back', 'x:sim:1:1'); ok('操作 eSIM 时不能换卡 2 的卡槽', '完成后再切换' in s.state()['toast'], s.state()); time.sleep(.3); s.shot('e4-sim'); s.wait(lambda: st(2)['job']['state'] == 'done', 12)
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
