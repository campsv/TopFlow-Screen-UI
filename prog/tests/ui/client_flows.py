"""Speed per device, disconnecting one.   client_flows.py RUNDIR SIM"""
import sys, time
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary); bad = 0; M = '02:00:00:00:00:01'
def ok(name, c, extra=''):
    global bad
    bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
try:
    s.unlock(); s.act('sub:devices.html'); time.sleep(5.5); s.html('devices'); h = open(run + '/out/devices.html').read(); ok('列表里有网速', '↓ 12.' in h or '↓ 11.' in h, h[:1500]); ok('没流量的不写', h.count('↓ ') == 1)
    s.act('x:dev:' + M); time.sleep(2.5); s.html('device'); h = open(run + '/out/device.html').read(); ok('详情里有上传下载', '正在下载' in h and 'Kbps' in h, h[:800])
    s.act('x:kick'); ok('断开要点两次', not s.calls('client.kick')); s.shot('kick-arm'); s.act('x:kick'); ok('断开连接', s.wait(lambda: s.calls('client.kick') and s.calls('client.kick')[-1]['params'] == {'macs': M}, 5), s.calls('client.kick')); time.sleep(.8); s.shot('kicked')
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc); e = open(run + '/err.log').read(); ok('没有内存错误', 'ERROR' not in e and 'runtime error' not in e, e[-1500:])
print('失败', bad); sys.exit(bool(bad))
