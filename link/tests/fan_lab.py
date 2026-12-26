#!/usr/bin/env python3
"""The fan turned off, with the real zwrt-datad and a made-up thermal zone.   fan_lab.py LINKD DATAD_BIN DATAD_SOURCE"""
import json, os, socket, subprocess, sys, tempfile, time, urllib.error, urllib.request
from pathlib import Path
LINKD, BIN, SRC = map(os.path.abspath, sys.argv[1:4]); HERE = os.path.dirname(os.path.abspath(__file__)); bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra, flush=True)
def port():
    with socket.socket() as s: s.bind(('127.0.0.1', 0)); return s.getsockname()[1]
def http(p, path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{p}{path}', None if body is None else json.dumps(body).encode(), {'Content-Type': 'application/json'}), timeout=12) as r: b = r.read(); return r.status, json.loads(b) if b[:1] == b'{' else b
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
def until(f, t=12):
    e = time.time() + t
    while time.time() < e:
        try:
            if f(): return True
        except (OSError, ValueError, KeyError): pass
        time.sleep(.1)
    return False
with tempfile.TemporaryDirectory() as d:
    b = Path(d); zone, fan = b / 'thermal/thermal_zone42', b / 'thermal/cooling_device9'
    for p in (zone, fan, b / 'data', b / 'net', b / 'proc', b / 'uci', b / 'home'): p.mkdir(parents=True)
    for p, v in ((zone / 'type', 'sys-therm-4'), (zone / 'temp', '48000'), (zone / 'mode', 'enabled'), (fan / 'type', 'pwm-fan'), (fan / 'cur_state', '1'), (b / 'pwm', '76'), (b / 'ft', '1'), (b / 'low', '0'),
                 (b / 'lt', 'thermal_enable:1'), (b / 'ld', '0 0 0'), (b / 'qos', ''), (b / 'qos.0', ''), (b / 'leases', ''), (b / 'mc', "option mode_main_state 'mode_power_on'\n")): p.write_text(v)
    for i, t in enumerate((44, 48, 53)): (zone / f'trip_point_{i}_temp').write_text(str(t * 1000)); (zone / f'trip_point_{i}_hyst').write_text('4000')
    DP, LP = port(), port(); Z = 'ZWRT_DATAD_'
    env = dict(os.environ, MOCK_MODEL_NAME='MU5252', MOCK_UCI_STATE_DIR=d + '/uci', MOCK_CALL_LOG=d + '/calls', LINK_PORT=str(LP), LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_LAN_ALL='1', LINK_HOME=d + '/home', LINK_DIR=d + '/home', LINK_QMI_DIR=d + '/home', LINK_CURL='/bin/false', LINK_QUICK='1', LINK_THERMAL=d + '/thermal', LINK_COOLING=d + '/cooling.conf',
               **{Z + k: str(v) for k, v in dict(UBUS_BIN=SRC + '/tests/mock_ubus.sh', UCI_BIN=SRC + '/tests/mock_uci.sh', IW_BIN='/usr/bin/false', OTA_DISABLE_AUTO=1, COOLING_CONFIG=b / 'cooling.conf', THERMAL_ROOT=b / 'thermal', NET_CLASS_ROOT=b / 'net', PROC_ROOT=b / 'proc', FAN_PWM_PATH=b / 'pwm',
                   FAN_THERMAL_ENABLE_PATH=b / 'ft', FAN_LOW_SPEED_MODE_PATH=b / 'low', LIQUID_THERMAL_ENABLE_PATH=b / 'lt', LIQUID_DRIVE_PATH=b / 'ld', QOS_LOG=b / 'qos', QOS_LOG_ROTATED=b / 'qos.0', DHCP_LEASES_PATH=b / 'leases', MC_STATE_PATH=b / 'mc').items()})
    log = open(d + '/log', 'w'); start = lambda: subprocess.Popen([BIN, '-b', '127.0.0.1', '-p', str(DP), '--data-dir', d + '/data'], env=env, stdout=log, stderr=log)
    D = start(); L = subprocess.Popen([LINKD, str(LP)], env=env, stdout=log, stderr=log)
    cool = lambda: http(DP, '/state')[1]['cooling']; pwm = lambda: int((b / 'pwm').read_text() or -1); curve = lambda: [(x['temperature_celsius'], x['pwm']) for x in cool()['custom_curve']]
    steps = lambda: [int((zone / f'trip_point_{i}_temp').read_text() or 0) // 1000 for i in range(3)]
    def heat(t): n = zone / 'temp.n'; n.write_text(str(t * 1000)); n.replace(zone / 'temp')
    def stays(v, secs=4): e = time.time() + secs; return all(pwm() in (v, -1) and not time.sleep(.05) for _ in iter(lambda: time.time() < e, False))
    def mode(m): r = http(LP, '/dev/fan', {'mode': m}); return r[0] == 200 or r
    try:
        ok('启动', until(lambda: http(DP, '/healthz')[0] == 200) and until(lambda: http(LP, '/version')[0] == 200))
        mine = [(40, 0), (47, 41), (58, 74), (65, 120), (73, 128), (80, 255)]
        http(DP, '/control', {'action': 'cooling.fan.set_curve', 'params': {'points': [{'temperature': t, 'pwm': p} for t, p in mine]}}); ok('原来：48° 时曲线在转', until(lambda: pwm() == 44 and curve() == mine), pwm())
        ok('原厂在 44° 就开始转', cool()['factory_curve'][0]['temperature_celsius'] == 44)
        r = mode('off'); ok('关闭', r is True and until(lambda: pwm() == 0), r)
        for t in (40, 48, 60, 70, 75): heat(t); until(lambda: cool()['fan']['temperature_celsius'] == t); ok(f'{t}° 不转', stays(0, 3), pwm())
        ok('原厂温控没有插手', (zone / 'mode').read_text() == 'disabled')
        heat(77); ok('77° 自己转起来', until(lambda: pwm() == 102), pwm()); heat(81); ok('81° 全速', until(lambda: pwm() == 255), pwm()); heat(60); ok('凉下来又停', until(lambda: pwm() == 0) and stays(0), pwm())
        (zone / 'temp').write_text('x'); ok('读不到温度，交还原厂温控', until(lambda: (zone / 'mode').read_text() == 'enabled')); heat(50); ok('读到了又停', until(lambda: pwm() == 0 and (zone / 'mode').read_text() == 'disabled'))
        ok('关闭时，原厂温控的三档也挪到 75° 以上', until(lambda: steps() == [75, 78, 80]), steps())
        D.terminate(); D.wait(15); ok('后端停下、交还原厂时，50° 也不到原厂的第一档', (zone / 'mode').read_text() == 'enabled' and min(steps()) == 75, steps())
        L.terminate(); L.wait(); [(zone / f'trip_point_{i}_temp').write_text(str(t * 1000)) for i, t in enumerate((44, 48, 53))]; L = subprocess.Popen([LINKD, str(LP)], env=env, stdout=log, stderr=log); ok('设备重新启动后再挪一次', until(lambda: steps() == [75, 78, 80], 30), steps())
        (b / 'pwm').write_text('76'); D = start(); ok('后端重新启动后仍是关闭', until(lambda: http(DP, '/healthz')[0] == 200) and until(lambda: pwm() == 0) and stays(0), pwm())
        r = mode('off'); mode('custom'); ok('关两次再用曲线，还是自己那条', r is True and until(lambda: curve() == mine), curve()); ok('用曲线时，原厂三档放回去', steps() == [44, 48, 53], steps())
        ok('常开', mode('always_on') is True and until(lambda: pwm() == 128)); ok('从常开关闭', mode('off') is True and until(lambda: pwm() == 0) and stays(0), pwm())
        L.terminate(); L.wait(); L = subprocess.Popen([LINKD, str(LP)], env=env, stdout=log, stderr=log); until(lambda: http(LP, '/version')[0] == 200); mode('custom'); ok('服务重新启动后还记得曲线', until(lambda: curve() == mine), curve())
        mode('off'); ok('换回原厂', mode('automatic') is True and until(lambda: (zone / 'mode').read_text() == 'enabled' and steps() == [44, 48, 53]), steps()); mode('custom'); ok('原厂再到曲线', until(lambda: curve() == mine), curve())
        ok('乱写的模式不收', http(LP, '/dev/fan', {'mode': 'x'})[0] == 400 and http(LP, '/dev/fan', {})[0] == 400)
        D.terminate(); D.wait(15); r = http(LP, '/dev/fan', {'mode': 'off'}); ok('后端不在时有说明', r[0] == 502 and r[1].get('error') == '无法读取风扇', r)
        D = start(); until(lambda: http(DP, '/healthz')[0] == 200); time.sleep(16); mode('off'); time.sleep(16); mode('off'); time.sleep(16); mode('custom'); ok('隔很久再切，也还是自己那条', until(lambda: curve() == mine), curve())
    finally:
        for p in (D, L):
            if p.poll() is None: p.terminate(); p.wait(15)
        if bad: print(open(d + '/log').read()[-2000:])
print('失败', bad); sys.exit(bool(bad))
