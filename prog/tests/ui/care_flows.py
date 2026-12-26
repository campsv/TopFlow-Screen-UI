"""上网时间、广告拦截、备份、月报: pages laid out by topflow-linkd.   care_flows.py RUNDIR SIM"""
import sys, time, json, os
os.environ['TZ'] = 'XXX%+d' % -((12 - time.gmtime().tm_hour) % 24); time.tzset()     # midday here, outside the night window
os.environ['LINK_BLOCK_ADS'] = os.environ['LINK_BLOCK_BAD'] = 'file:///nonexistent'
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else str(extra)[:800], flush=True)
def go(*a):
    for x in a: s.act(x)
def has(sel, t=8): return s.wait(lambda: s.rect(sel), t)
def text(t, w=8):
    def f():
        s.cmd(f"html {run}/out/_now.html")
        try: return t in open(run + '/out/_now.html').read()
        except OSError: return False
    return s.wait(f, w)
MAC = '32:03:f1:e9:5c:ab'
def rule(): return [d for d in s.link('/care')['devices'] if d['mac'] == MAC][0]
try:
    [open(run + f'/card/q{i}', 'w').write(v) for i, v in enumerate(('30 0', '40 0', '60 0'))]
    s.dev(clients=[{"mac": MAC, "name": "Secret", "ip": "192.168.0.101"}, {"mac": "aa:bb:cc:00:11:22", "name": "Guest-Phone", "ip": "192.168.0.50"}]); time.sleep(2)
    s.unlock(); go('sub:settings.html'); ok('设置里有这几项', has('a[href="act:sub:stsplit.html"]') and has('a[href="act:sub:sttime.html"]') and has('a[href="act:sub:stblock.html"]') and has('a[href="act:sub:stbackup.html"]'))
    go('sub:sttime.html'); ok('上网时间：列出设备', text('Secret', 12) and text('Guest-Phone')); time.sleep(.4); s.shot('time')
    go('x:sa:0'); ok('点进一台', s.wait(lambda: s.state()['page'] == 'sttimedev.html', 5) and text('每晚断网')); time.sleep(.4); s.shot('timedev')
    go('x:sa:2'); ok('选 22 点断网', s.wait(lambda: rule()['win'][0]['on'] and rule()['win'][0]['from'] == 1320, 6), rule())
    ok('出现“哪几天”', text('仅上学日前一晚')); go('x:sa:5'); ok('改成上学日前一晚', s.wait(lambda: rule()['win'][0]['days'] == 79, 6), rule())
    go('x:sa:8'); ok('每天限 2 小时', s.wait(lambda: rule()['quota'] == 120, 6), rule()); time.sleep(.5); s.shot('timedev-set')
    ok('有暂停按钮', text('暂停上网 1 小时')); n = text('暂停上网 1 小时')
    acts = json.loads(json.dumps(s.link('/stats/screen?page=timedev')))['acts']; k = [i for i, a in enumerate(acts) if a['path'] == '/care/pause' and '"min":60' in a['body']][0]
    go(f'x:sa:{k}'); ok('暂停 1 小时', s.wait(lambda: rule()['off'] and '暂停至' in rule()['why'], 6), rule()); ok('提示已保存', s.wait(lambda: '已保存' in s.state()['toast'], 4))
    ok('页面显示断网中和放行按钮', text('断网中') and text('放行 1 小时')); time.sleep(.4); s.shot('timedev-off')
    acts = s.link('/stats/screen?page=timedev')['acts']; k = [i for i, a in enumerate(acts) if a['path'] == '/care/pass' and '"min":0' in a['body']][0]
    go(f'x:sa:{k}'); ok('取消暂停', s.wait(lambda: not rule()['off'], 6), rule())
    go('back'); ok('列表上标着已设置', text('已设置', 12))
    go('back', 'sub:stblock.html'); ok('拦截页', text('拦截广告和恶意网站')); time.sleep(.4); s.shot('block-off')
    go('x:sa:0'); ok('打开拦截', s.wait(lambda: s.link('/care')['block']['on'], 6)); ok('页面列出开关和设备', text('适用设备') and text('Guest-Phone')); time.sleep(.6); s.shot('block-on')
    acts = s.link('/stats/screen?page=block')['acts']; k = [i for i, a in enumerate(acts) if a['path'] == '/care/block' and 'false' in a['body'] and '"on"' in a['body']][0]
    go(f'x:sa:{k}'); ok('关拦截要点两次', s.link('/care')['block']['on'] and s.wait(lambda: s.state()['toast'] != '', 3)); go(f'x:sa:{k}'); ok('已关闭', s.wait(lambda: not s.link('/care')['block']['on'], 6))
    go('back', 'sub:stbackup.html'); ok('备份页', text('立即备份')); go('x:sa:0'); ok('备份完成', s.wait(lambda: any(not b['auto'] for b in s.link('/care')['backups']), 6) and s.wait(lambda: '备份完成' in s.state()['toast'], 4))
    ok('列出来能恢复、删除', text('手动备份') and text('恢复')); time.sleep(.4); s.shot('backup')
    acts = s.link('/stats/screen?page=backup')['acts']; k = [i for i, a in enumerate(acts) if a['path'] == '/care/snapdel'][0]; n0 = len(s.link('/care')['backups'])
    go(f'x:sa:{k}', f'x:sa:{k}'); ok('删除一份（点两次）', s.wait(lambda: len(s.link('/care')['backups']) == n0 - 1, 6))
    go('back', 'sub:data.html'); go('sub:usage.html', 'x:acc:3'); ok('月报页', text('月合计') and text('各卡用量')); time.sleep(.4); s.shot('month')
    go('x:sa:1'); ok('换到上月', text("seg-on'>上月") or text('seg-on">上月'))
finally:
    s.link('/care/time', {'mac': MAC, 'win': [{'on': False}], 'quota': 0})
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
