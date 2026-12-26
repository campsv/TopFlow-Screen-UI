#!/usr/bin/env python3
"""三张卡的短信：读、标已读、删、发，以及模块不答、不收、要签名的时候。   test_sms.py LINKD   (TZ=Asia/Shanghai)"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.error, urllib.parse, urllib.request
os.environ['TZ'] = 'Asia/Shanghai'; time.tzset()
HERE = os.path.dirname(os.path.abspath(__file__)); BIN = os.path.abspath(sys.argv[1]); DP, LP = 29450, 29451; bad = 0
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else json.dumps(extra, ensure_ascii=False)[:900], flush=True)
def http(port, path, body=None):
    try:
        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', None if body is None else json.dumps(body).encode()), timeout=60) as f: return f.status, json.load(f)
    except urllib.error.HTTPError as e: return e.code, json.loads(e.read() or b'{}')
dev = lambda **k: http(DP, '/dev/' + urllib.parse.quote(json.dumps(k)))[1]
def mod(n, **k): m = dev()['mods']; m[n].update(k); return dev(mods=m)['mods'][n]
def drop(n, *k):
    m = dev()['mods']
    for x in k: m[n].pop(x, 0)
    dev(mods=m)
def until(f, s=8):
    e = time.time() + s
    while time.time() < e:
        if f(): return True
        time.sleep(.2)
    return False
sms = lambda q='': http(LP, '/sms' + q)[1]; one = lambda c: sms('?card=' + c); cards = lambda: {c['card']: c for c in http(LP, '/sms/state')[1]['cards']}
u16 = lambda t: t.encode('utf-16-be').hex().upper()
row = lambda i, num, text, date, tag=1, **k: {"id": str(i), "number": num, "content": u16(text), "tag": str(tag), "date": date, **k}
d = tempfile.mkdtemp(); sim = subprocess.Popen([sys.executable, HERE + '/sim_card.py', d, str(DP)])
until(lambda: subprocess.run(['curl', '-sf', '--noproxy', '*', f'http://127.0.0.1:{DP}/state'], capture_output=True).returncode == 0)
err = open(d + '/err', 'w'); p = subprocess.Popen([BIN, str(LP)], stderr=err, env=dict(os.environ, LINK_QMI_DIR=d, LINK_DATAD=str(DP), LINK_DATAD_LAN=str(DP), LINK_CURL=HERE + '/fake_curl.py', LINK_ADB=HERE + '/fake_adb.py', ADB_COUNT='1', LINK_DIR=d, LINK_QUICK='1', LINK_LAN_ALL='1', LINK_HOME=d, LINK_MWAN3='/bin/true'))
try:
    until(lambda: subprocess.run(['curl', '-sf', '--noproxy', '*', f'http://127.0.0.1:{LP}/version'], capture_output=True).returncode == 0)
    ok('三张卡都读到', until(lambda: all(c['ok'] for c in cards().values()) and len(cards()) == 3), cards())
    s = sms(); c = cards(); ok('卡 2 那条的内容、号码、时间', [(m['id'], m['num'], m['text'][:6], m['at'], m['date'], m['unread']) for m in s['list'] if m['card'] == '4G1'] == [(1, '10086', '【中国移动】', 1797424867, '12-16 20:41', 1)], s)
    ok('三张卡合在一起，新的在前', [(m['card'], m['id']) for m in s['list']] == [('5G', 48), ('4G1', 1), ('5G', 47)], s['list'])
    ok('每张卡的未读和最新一条', [(c[k]['unread'], c[k]['total'], c[k]['last']) for k in ('5G', '4G1', '4G2')] == [(1, 2, 48), (1, 1, 1), (0, 0, 0)] and c['4G1']['last_at'] == 1797424867 and c['4G1']['max'] == 100, c)
    ok('只看一张卡', [m['card'] for m in one('4G2')['list']] == [] and len(one('5G')['list']) == 2 and len(one('5G')['cards']) == 1, one('5G'))
    ok('没有编号的不列出来', 'SECRET' not in json.dumps(s))

    mod('2', msgs=[row(5, '+8613800138000', '第一行\n第二行 😀 “引号” <b>', '26,12,17,08,00,00,+32'), row(6, u16('Telegram'), 'code 12345', '26,12,17,08,30,00,+,32', 1), row(7, '10000', '小时写的时区', '26,12,17,09,00,00,+8', 0),
                   row(8, '95588', '发出去的', '26,12,17,09,05,00,+32', 2), row(9, '95588', '发送失败', '26,12,17,09,06,00,+32', 3), row(10, '1', '草稿', '26,12,17,09,07,00,+32', 4), row(11, '10001', '存在卡上的', '26,12,17,09,08,00,+32', 1, sim=1)])
    ok('新来的短信自己就出来', until(lambda: cards()['4G2']['total'] == 6), cards()); l = {m['id']: m for m in one('4G2')['list']}
    ok('换行、表情、引号都不变', l[5]['text'] == '第一行\n第二行 😀 “引号” <b>', l[5]); ok('名字当号码的也认得', l[6]['num'] == 'Telegram' and l[6]['at'] == 1797467400, l[6])
    ok('两种时区写法是同一个时间', l[7]['at'] == 1797469200 and l[7]['date'] == '12-17 09:00', l[7]); ok('发出的、没发出的分得清', l[8]['out'] == 1 and 'failed' not in l[8] and l[9]['failed'] and not l[7]['out'], l)
    ok('草稿不算，存在卡上的也读到', 10 not in l and l[11]['text'] == '存在卡上的'); ok('最新一条是收到的', cards()['4G2']['last'] == 11 and cards()['4G2']['unread'] == 3, cards()['4G2'])

    c, r = http(LP, '/sms/read', {'card': '4G2', 'ids': [5, 11]}); ok('标成已读', c == 200 and cards()['4G2']['unread'] == 1 and [x['tag'] for x in dev()['mods']['2']['msgs'] if x['id'] in ('5', '11')] == ['0', '0'], r)
    c, r = http(LP, '/sms/delete', {'card': '4G2', 'ids': [6, 9]}); ok('删掉两条', c == 200 and sorted(m['id'] for m in one('4G2')['list']) == [5, 7, 8, 11], r)
    ok('别的卡没动', cards()['4G1']['total'] == 1 and cards()['5G']['total'] == 2)
    c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '10086', 'text': '查流量 😀'}); t = dev()['mods']['1']['sent'][-1]
    ok('用卡 2 发', c == 200 and t['to'] == '10086' and t['text'] == '查流量 😀' and t['enc'] == 'UNICODE' and t['time'].endswith(';+8') and t['time'].count(';') == 6, [r, t]); m = one('4G1')['list'][0]; ok('发出的马上在列表里', m['out'] == 1 and m['text'] == '查流量 😀' and abs(m['at'] - time.time()) < 30, m)
    c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '+8613800138000', 'text': 'A' * 100}); ok('长的英文用省的编码', c == 200 and dev()['mods']['1']['sent'][-1]['enc'] == 'GSM7_default', r)
    n = len(dev()['mods']['1']['sent']); bad_ = [http(LP, '/sms/send', {'card': '4G1', **b}) for b in ({'to': '', 'text': 'x'}, {'to': '10086a', 'text': 'x'}, {'to': '1', 'text': 'x'}, {'to': '10086'}, {'to': '10086', 'text': '长' * 671}, {'to': '10086;1', 'text': 'x'})] + [http(LP, '/sms/send', {'card': '4G9', 'to': '10086', 'text': 'x'})]
    ok('填得不对的不发', all(c == 400 and r['error'] for c, r in bad_) and len(dev()['mods']['1']['sent']) == n, bad_)

    for way in ('md5', 'swap', 'sha'):
        mod('1', sign=way, sent=[]); c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '10086', 'text': way}); ok('要签名的模块（%s）只发一次' % way, c == 200 and [x['text'] for x in dev()['mods']['1']['sent']] == [way], r)
    drop('1', 'sign'); mod('1', end='2'); c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '10086', 'text': '无服务'}); ok('没发出去就直说', c == 502 and '发送失败' in r['error'] and one('4G1')['list'][0]['failed'], r); drop('1', 'end')
    mod('1', mute=1); t0 = time.time(); c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '10086', 'text': '没有回音'}); ok('模块不说结果时，看列表里有没有', c == 200 and time.time() - t0 < 8 and one('4G1')['list'][0]['text'] == '没有回音', r); drop('1', 'mute')
    mod('1', refuse=1); c, r = http(LP, '/sms/send', {'card': '4G1', 'to': '10086', 'text': 'x'}); c2, r2 = http(LP, '/sms/delete', {'card': '4G1', 'ids': [1]}); ok('模块不接受就直说', c == c2 == 502 and '拒绝' in r['error'] and '删除失败' in r2['error'], [r, r2]); drop('1', 'refuse')
    mod('1', deaf=1); c, r = http(LP, '/sms/delete', {'card': '4G1', 'ids': [1]}); ok('嘴上说好、其实没删，也看得出来', c == 502 and any(m['id'] == 1 for m in one('4G1')['list']), r); drop('1', 'deaf')
    mod('2', svc='idle'); c, r = http(LP, '/sms/delete', {'card': '4G2', 'ids': [7]}); ok('短信程序没在运行：启动它，再删一次', c == 200 and not any(m['id'] == 7 for m in one('4G2')['list']) and dev()['mods']['2']['svc'] == 'up', r)
    mod('2', svc='gone'); c, r = http(LP, '/sms/delete', {'card': '4G2', 'ids': [8]}); ok('启动不了：说原因，短信还在', c == 502 and '短信服务未运行' in r['error'] and any(m['id'] == 8 for m in one('4G2')['list']), r)
    ok('这张卡写明收不到新短信', not cards()['4G2']['ok'] and '无法接收新短信' in cards()['4G2']['why'] and cards()['4G2']['total'] > 0, cards()['4G2'])
    c, r = http(LP, '/sms/send', {'card': '4G2', 'to': '10086', 'text': 'x'}); ok('发送也一样，不会空等', c == 502 and '短信服务未运行' in r['error'], r); drop('2', 'svc'); time.sleep(.1)
    n = dev()['mods']['1'].get('looks', 0); time.sleep(3); ok('平时不一直去问', dev()['mods']['1'].get('looks', 0) == n, n)
    mod('1', down=1); ok('模块不答：说原因，读到过的还在', until(lambda: not cards()['4G1']['ok']) and cards()['4G1']['why'] == '模块无响应' and any(m['id'] == 1 for m in one('4G1')['list']), cards()); c, r = http(LP, '/sms/read', {'card': '4G1', 'ids': [1]}); ok('这时标已读会说没成', c == 502 and '无响应' in r['error'], r)
    drop('1', 'down'); mod('1', locked=1); ok('模块不肯交出来：说原因', until(lambda: cards()['4G1']['why'] == '无法读取模块内的短信'), cards()); drop('1', 'locked'); ok('恢复后又好了', until(lambda: cards()['4G1']['ok']))
    mod('1', msgs=[row(i, '10086', '第 %d 条' % i, '26,12,17,%02d,%02d,00,+32' % (i // 60, i % 60), 0) for i in range(1, 101)]); ok('存满 100 条也全读到', until(lambda: cards()['4G1']['total'] == 100) and one('4G1')['list'][0]['id'] == 100, cards()['4G1'])

    c, r = http(LP, '/sms/read', {'card': '5G', 'ids': [48]}); ok('卡 1 标已读', c == 200 and cards()['5G']['unread'] == 0, r); c, r = http(LP, '/sms/delete', {'card': '5G', 'ids': [47]}); ok('卡 1 删除', c == 200 and cards()['5G']['total'] == 1, r)
    c, r = http(LP, '/sms/send', {'card': '5G', 'to': '10010', 'text': 'CXLL'}); a = [x for x in dev()['calls'] if x[0] == 'control' and x[1] == 'sms.send_raw'][-1][2]; ok('卡 1 发', c == 200 and a['number'] == '10010' and bytes.fromhex(a['message_hex']).decode('utf-16-be') == 'CXLL' and a['sender'] == 'host' and a['sms_time'].endswith(';+8'), a)
    # 清空
    state = lambda: http(LP, '/sms/state')[1]; marks = lambda *k: {'cards': {c: cards()[c]['mark'] for c in k or cards() if cards()[c]['mark']}}; end = lambda s=60: until(lambda: not state()['clear']['run'], s) and state()['clear']
    left = lambda n: [x['id'] for x in dev()['mods'][n]['msgs']]; many = lambda a, b: [row(i, '10086', '第 %d 条' % i, '26,12,17,%02d,%02d,00,+32' % (i // 60, i % 60), 0) for i in range(a, b)]
    full = lambda: (mod('1', msgs=many(1, 101)), mod('2', msgs=many(1, 31)), until(lambda: (cards()['4G1']['total'], cards()['4G2']['total']) == (100, 30)))
    ok('清空前没有这一项', 'clear' not in state()); full(); m1 = marks('4G1'); c, r = http(LP, '/sms/clear', m1); ok('马上回答，自己接着做', c == 200 and r['clear']['run'] and '正在清空卡 2' in r['clear']['step'], r)
    ok('做的时候不接第二个', http(LP, '/sms/clear', marks('4G2'))[0] == 409); e = end(); ok('清空一张卡：100 条都没了', e and e['ok'] and e['text'] == '已删除 100 条短信' and left('1') == [] and cards()['4G1']['total'] == 0 and cards()['4G1']['mark'] == '', e); ok('别的卡没动', len(left('2')) == 30 and cards()['5G']['total'] == 1)
    full(); m = marks('4G1'); mod('1', msgs=many(1, 101) + [row(101, '95588', '验证码 1234', '26,12,17,23,00,00,+32')]); http(LP, '/sms/clear', m); e = end(); ok('确认以后才到的短信留着', left('1') == ['101'] and e['ok'] and e['text'] == '已删除 100 条短信', [left('1'), e])
    mod('1', msgs=[row(i, '1', '老的', '26,12,17,08,00,00,+32', 0) for i in (3, 4)]); until(lambda: cards()['4G1']['total'] == 2); m = marks('4G1'); mod('1', msgs=[row(2, '1', '编号重新用了', '26,12,17,09,00,00,+32')]); http(LP, '/sms/clear', m); end(); ok('编号小、时间新的也留着', left('1') == ['2'], left('1'))
    full(); http(LP, '/sms/clear', marks()); e = end(); ok('三张卡一起清空', e['ok'] and e['text'] == '已删除 131 条短信' and left('1') == left('2') == [] and all(c['total'] == 0 for c in cards().values()), [e, cards()])
    full(); mod('1', deaf=1); http(LP, '/sms/clear', marks()); e = end(); ok('一张卡不肯删：说剩多少，别的照样清空', not e['ok'] and e['text'] == '已删除 30 条短信，卡 2 剩余 100 条：模块删除失败' and left('2') == [] and len(left('1')) == 100, e); drop('1', 'deaf')
    full(); mod('1', wears=2); http(LP, '/sms/clear', marks('4G1')); e = end(); ok('删到一半不肯了：两个数都对', not e['ok'] and e['text'] == '已删除 40 条短信，卡 2 剩余 60 条：模块删除失败' and len(left('1')) == 60 == cards()['4G1']['total'], e); drop('1', 'wears')
    m = marks('4G1'); mod('1', down=1); http(LP, '/sms/clear', m); e = end(); ok('模块不答：一条没删也直说', not e['ok'] and e['text'] == '未删除短信，卡 2 剩余 60 条：模块无响应', e); drop('1', 'down'); until(lambda: cards()['4G1']['ok'])
    full(); mod('2', svc='gone'); http(LP, '/sms/clear', marks('4G2')); e = end(); ok('短信服务起不来：说原因', e['text'] == '未删除短信，卡 3 剩余 30 条：模块的短信服务未运行', e); mod('2', svc='idle'); http(LP, '/sms/clear', marks('4G2')); e = end(); ok('能启动就启动后清空', e['ok'] and left('2') == [], e); drop('2', 'svc')
    dev(sms1=[{"id": i, "num": "1", "date": "12-17 09:%02d" % i, "received_at": 1797469920 + i, "unread": 0, "tag": 0, "text": "x"} for i in range(1, 46)], stuck1=1); time.sleep(2.2); m = marks('5G'); http(LP, '/sms/clear', m); e = end(); ok('卡 1 删不掉：说剩多少', e['text'] == '未删除短信，卡 1 剩余 45 条：删除失败', e)
    dev(stuck1=0); http(LP, '/sms/clear', m); e = end(); ok('卡 1 分几次清空', e['ok'] and e['text'] == '已删除 45 条短信' and dev()['sms1'] == [] and cards()['5G']['total'] == 0, e)
    ok('没有短信时也不报错', http(LP, '/sms/clear', {'cards': {'5G': '9.9'}})[0] == 200 and end()['text'] == '已删除 0 条短信'); no = state()['clear']['no']
    ok('填得不对的都不做', [http(LP, '/sms/clear', b)[0] for b in ({}, {'cards': {}}, {'cards': {'4G9': '1.1'}}, {'cards': {'4G1': ''}}, {'cards': {'4G1': '1.1x'}}, {'cards': {'4G1': 5}}, {'cards': {'4G1': '-1.5'}}, {'cards': ['4G1']})] == [400] * 8 and state()['clear']['no'] == no)
    ok('不认得的都拒绝', http(LP, '/sms/burn', {'card': '5G'})[0] == 404 and http(LP, '/sms/read', {'card': '4G1'})[0] == 400 and http(LP, '/sms/read', {'card': '4G1', 'ids': ['1;2']})[0] == 400)
finally:
    p.terminate(); p.wait(); sim.kill(); sim.wait(); e = open(d + '/err').read(); ok('服务程序没有报内存错误', not e, e); shutil.rmtree(d)
print('失败 %d 项' % bad); sys.exit(bool(bad))
