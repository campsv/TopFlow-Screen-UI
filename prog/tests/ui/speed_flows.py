"""The speed test page.   speed_flows.py RUNDIR SIM"""
import os, subprocess, sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim, ROOT
run, binary = sys.argv[1], sys.argv[2]; sp = subprocess.Popen([sys.executable, os.path.dirname(ROOT) + '/link/tests/fake_speed.py', '29467', '230', '45'])
s = Sim(run, binary=binary); bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
job = lambda: s.link('/dev')['job']
try:
    s.unlock(); s.act('sub:signal.html'); s.act('sub:speed.html'); s.wait(lambda: s.rect('a[href="act:x:spline:1"]'), 5); time.sleep(1); s.shot('speed')
    s.act('x:speed'); ok('开始', s.wait(lambda: job()['kind'] == 'speed', 4)); time.sleep(1.6); s.shot('speed-down'); ok('轮到上传', s.wait(lambda: s.link('/dev')['speed']['stage'] == 'up', 8)); time.sleep(1.2); s.shot('speed-up'); ok('测完', s.wait(lambda: job()['state'] == 'done', 12)); time.sleep(1); s.shot('speed-done'); v = s.link('/dev')['speed']; ok('数字对', 195 < v['down'] < 265 and 35 < v['up'] < 60, v)
    os.makedirs(run + '/bin', exist_ok=True); open(run + '/bin/speedtaier', 'w').write('#!/bin/sh\necho "$@" > "$(dirname "$0")/args"\nsleep 3\necho \'{"DataUsageBytes":123456789,"Error":"","Tests":[{"Status":"failed","Error":"x"},{"Status":"ok","Node":{"City":"深圳","Operator":"移动"},"IdleLatency":{"MedianMs":12.5,"JitterMs":1.2},"Download":{"Mbps":512.3},"Upload":{"Mbps":61.7}}]}\'\n'); os.chmod(run + '/bin/speedtaier', 0o755)
    s.act('x:spsrv:1'); time.sleep(.5); s.shot('speed-taier'); s.act('x:speed'); ok('全球网测：开始', s.wait(lambda: job()['kind'] == 'speed' and job()['state'] == 'running', 4)); ok('全球网测：测完', s.wait(lambda: job()['state'] == 'done', 20), job()); time.sleep(1.5); s.shot('speed-taier-done')
    v = s.link('/dev')['speed']; ok('全球网测：数字和节点', abs(v['down'] - 512.3) < .1 and abs(v['up'] - 61.7) < .1 and v['node'] == '深圳 移动', v); ok('全球网测：参数', '--json' in open(run + '/bin/args').read() and '--no-update-check' in open(run + '/bin/args').read())
    s.act('x:spsrv:0')
    s.act('x:spline:0'); s.act('x:splite'); s.act('x:speed'); ok('只测 5G', s.wait(lambda: job()['state'] == 'running' and s.link('/dev')['speed']['line'] == '5G', 5)); time.sleep(.6); s.act('x:speed'); ok('停止', s.wait(lambda: job()['error'] == '已停止', 5), job()); time.sleep(1); s.shot('speed-stop')
finally:
    rc = s.close(); sp.kill(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
