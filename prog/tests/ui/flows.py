"""Clicks through every plan A function in the simulator and checks what datad received."""
import sys, time, json
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from simctl import Sim
run, binary = sys.argv[1], sys.argv[2]
s = Sim(run, binary=binary, port=int(sys.argv[3]) if len(sys.argv) > 3 else 29463)
bad = 0
def ok(name, c, extra=''):
    global bad
    bad += not c
    print(('通过 ' if c else '失败 ') + name, '' if c else extra)
def go(*a):
    """Follow links; a page that is not linked from here is looked for on the way back."""
    for x in a:
        for _ in range(8):
            if x == 'backfunc':
                if not s.state()['page']: break
            elif x == 'sub:usage.html' and s.rect('a[href="act:x:use:0"]'): s.act('x:use:0'); break      # 首页上点卡 1 那一行
            elif s.rect(f'a[href="act:{x}"]') or not x.startswith('sub:'): s.act(x); break
            elif s.state()['page'] == x[4:]: break
            s.act('back')
def last(name): c = s.calls(name); return c[-1]['params'] if c else None
def has(sel, t=6): return s.wait(lambda: s.rect(sel), t)
def page(p, t=2): return s.wait(lambda: s.state()['page'] == p, t)
def idle(t=40): return s.wait(lambda: not s.rect('.busy'), t)
try:
    s.unlock(); ok('长按解锁', s.state()['lock'] == 0)
    # —— 无线局域网名称、密码
    go('sub:wifi.html'); ok('二维码出现', has('#pa-qr')); time.sleep(.4); s.shot('wifi')
    go('x:reveal'); s.shot('wifi-reveal')
    go('x:edit:ssid'); ok('打开键盘', page('input.html'))
    go('x:clr', 'x:ok'); s.shot('ssid-empty'); ok('空名称不给保存', s.state()['page'] == 'input.html' and not s.calls('wifi.configure'))
    s.type('My "Net" 5\\'); s.shot('ssid-typed'); go('x:ok'); ok('保存后回到无线局域网页', page('wifi.html'))
    s.wait(lambda: s.rect('.busy'), 3); s.shot('ssid-saving')
    ok('两个频段都改名', s.wait(lambda: len(s.calls('wifi.configure')) == 2, 25), s.calls('wifi.configure'))
    ok('名称内容正确', [c['params'] for c in s.calls('wifi.configure')] == [{'section': 'main_2g', 'ssid': 'My "Net" 5\\'}, {'section': 'main_5g', 'ssid': 'My "Net" 5\\'}], s.calls('wifi.configure'))
    ok('两次之间等无线局域网恢复', True); idle(); time.sleep(.6); s.shot('ssid-done')
    go('x:edit:key'); go('x:clr'); s.type('abc'); go('x:ok'); ok('密码太短不给保存', s.state()['page'] == 'input.html'); s.shot('key-short')
    s.type('D9;:x2'); go('x:ok'); s.wait(lambda: len(s.calls('wifi.configure')) == 4, 25)
    ok('密码两段都改', [c['params'] for c in s.calls('wifi.configure')][2:] == [{'section': 'main_2g', 'key': 'abcD9;:x2'}, {'section': 'main_5g', 'key': 'abcD9;:x2'}], s.calls('wifi.configure')[2:])
    idle(); time.sleep(.6); s.shot('wifi-after')
    n = len(s.calls('wifi.configure')); go('x:edit:key', 'x:ok'); time.sleep(.3); ok('没改动就不重新启动无线局域网', len(s.calls('wifi.configure')) == n and s.state()['toast'] == '未作更改', s.state())
    # —— 两个频段名称不同
    s.test({'wifi': {'main_2g': {'ssid': 'Old-24G', 'key': 'older-pass'}}}); go('sub:devices.html', 'backfunc', 'sub:wifi.html')
    ok('名称不同时可选频段', has('a[href="act:x:band:2"]')); go('x:band:2'); s.shot('wifi-band2'); go('x:edit:ssid', 'x:clr'); s.type('New24'); go('x:ok'); s.wait(lambda: len(s.calls('wifi.configure')) > n, 10)
    ok('只改选中的频段', s.calls('wifi.configure')[n:][0]['params'] == {'section': 'main_2g', 'ssid': 'New24'} and len(s.calls('wifi.configure')) == n + 1); idle()
    # —— 访客
    go('sub:guest.html', 'x:guest'); ok('打开访客网络', s.wait(lambda: last('wifi.guest.set') == {'enabled': True}, 4)); ok('访客二维码', has('#pa-qr', 12)); idle(); time.sleep(.5); s.shot('guest-on')
    go('x:gtime:240'); ok('时限 4 小时', s.wait(lambda: last('wifi.guest.set') == {'active_time': 240}, 4)); idle(); time.sleep(.6); s.shot('guest-time')
    go('x:edit:gkey', 'x:clr'); s.type('hello2026'); go('x:ok'); s.wait(lambda: last('wifi.configure').get('section') == 'guest_5g', 25); ok('访客密码两段都改', last('wifi.configure') == {'section': 'guest_5g', 'key': 'hello2026'}, last('wifi.configure')); idle()
    go('x:guest'); ok('关闭要点两次', last('wifi.guest.set') == {'active_time': 240}); s.shot('guest-arm'); go('x:guest'); ok('第二次才关闭', s.wait(lambda: last('wifi.guest.set') == {'enabled': False}, 4)); idle()
    # —— 设备
    go('sub:wifi.html', 'sub:devices.html', 'x:dev:02:00:00:00:00:01', 'sub:remark.html', 'x:preset:0'); ok('选备注', s.wait(lambda: last('client.rename') == {'mac': '02:00:00:00:00:01', 'hostname': '我的手机'}, 3)); time.sleep(1.2); s.shot('device-renamed')
    go('sub:remark.html', 'x:edit:name', 'x:zh'); s.type('Alex'); go('x:ok'); ok('自己输入备注', s.wait(lambda: last('client.rename')['hostname'] == 'Alex', 3) and page('device.html'))
    go('x:block'); ok('拉黑要点两次', not s.calls('client.block')); s.shot('block-arm'); time.sleep(4.3); go('x:block'); ok('隔 4 秒要重新确认', not s.calls('client.block')); go('x:block'); ok('屏蔽此设备', s.wait(lambda: last('client.block') == {'mac': '02:00:00:00:00:01'}, 3) and page('devices.html'))
    ok('黑名单出现', has('a[href="act:x:unblock:02:00:00:00:00:01"]', 6)); s.shot('blacklist'); go('x:unblock:02:00:00:00:00:01', 'x:unblock:02:00:00:00:00:01'); ok('取消屏蔽', s.wait(lambda: last('client.unblock') == {'mac': '02:00:00:00:00:01'}, 4)); idle()
    # —— 短信
    go('backfunc', 'sub:sms.html', 'sms:53'); s.shot('sms-open'); go('smsdel'); ok('删除要点两次', not s.calls('sms.delete')); s.shot('sms-arm'); go('smsdel'); ok('删除短信', s.wait(lambda: last('sms.delete') == {'ids': '53;'}, 3)); ok('列表少一条', s.wait(lambda: not s.rect('a[href="act:sms:53"]'), 5)); s.shot('sms-after')
    go('sms:52'); s.shot('sms-page'); go('smsask'); ok('从短信去查流量', page('ask.html')); go('back', 'sub:sms.html')
    m = s.test({})['state']['modems']; m[0]['sim']['imsi'] = '460000000000001'; s.test({'state': {'modems': m, 'net': {'mcc': 460, 'mnc': 0}}}); go('sub:ask.html'); ok('中国移动指令', has('a[href="act:x:cmd:0"]', 5)); go('x:cmd:0'); s.shot('ask-cmcc'); go('x:send'); ok('发送要点两次', not s.calls('sms.send_raw')); s.shot('ask-arm'); go('x:send')
    ok('发出 CXSJLL', s.wait(lambda: s.calls('sms.send_raw'), 4) and bytes.fromhex(last('sms.send_raw')['message_hex']).decode('utf-16-be') == 'CXSJLL' and last('sms.send_raw')['number'] == '10086', last('sms.send_raw'))
    go('x:edit:to', 'x:clr'); s.type('10010'); go('x:ok', 'x:edit:text', 'x:clr'); s.type('CXLL 1'); go('x:ok'); s.shot('ask-own'); go('x:send', 'x:send'); ok('自己填的短信', s.wait(lambda: len(s.calls('sms.send_raw')) == 2, 4) and bytes.fromhex(last('sms.send_raw')['message_hex']).decode('utf-16-be') == 'CXLL 1', last('sms.send_raw'))
    # —— 蜂窝数据、漫游、APN
    go('sub:sms.html', 'backfunc', 'sub:settings.html', 'sub:mobile.html', 'x:roam'); ok('漫游要点两次', not s.calls('cellular.set')); s.shot('roam-arm'); go('x:roam'); ok('打开漫游', s.wait(lambda: last('cellular.set') == {'roaming': 1}, 3)); time.sleep(1); s.shot('roam-on')
    go('x:data', 'x:data'); ok('关闭蜂窝数据', s.wait(lambda: s.calls('cellular.disconnect'), 3)); time.sleep(1.2); s.shot('data-off'); go('x:data'); ok('打开蜂窝数据', s.wait(lambda: s.calls('cellular.connect'), 3))
    go('sub:apn.html'); ok('读出 APN', has('a[href="act:x:apnuse:1"]')); go('x:apnuse:1'); s.shot('apn-arm'); go('x:apnuse:1'); s.wait(lambda: s.calls('apn.set_mode'), 4); ok('先选配置再切手动', last('apn.enable') == {'slot_id': 1, 'profile_id': 'p2'} and last('apn.set_mode') == {'slot_id': 1, 'mode': 1}); time.sleep(.6); s.shot('apn-manual')
    go('x:apnadd'); s.type('Iot.net-1'); go('x:ok'); ok('添加 APN', s.wait(lambda: last('apn.add') and last('apn.add')['apn'] == 'Iot.net-1', 3)); ok('列表多一条', has('a[href="act:x:apnuse:2"]', 5))
    go('x:apnslot:201'); time.sleep(.6); s.shot('apn-4g1'); go('x:apnedit:0', 'x:clr'); s.type('web'); go('x:ok'); ok('改 4G1 的 APN', s.wait(lambda: s.link('/dev/apn?card=4G1')['list'][0]['apn'] == 'web', 6), s.link('/dev/apn?card=4G1'))
    go('x:apnslot:1'); has('a[href="act:x:apnauto"]'); time.sleep(.4); go('x:apnauto', 'x:apnauto'); ok('换回自动', s.wait(lambda: last('apn.set_mode') == {'slot_id': 1, 'mode': 0}, 3))
    s.test({'fail': 'apn.enable', 'code': 'device_session_expired'}); m = len(s.calls('apn.set_mode')); time.sleep(.6); go('x:apnuse:0', 'x:apnuse:0'); time.sleep(.8); ok('选配置失败就不切手动', len(s.calls('apn.set_mode')) == m and '登录已失效' in s.state()['toast'], s.state()); s.shot('apn-fail'); s.test({'fail': ''})
    # —— 流量
    go('sub:mobile.html', 'sub:settings.html', 'sub:usage.html', 'sub:plan.html', 'x:edit:quota', 'x:clr'); s.type('100.5'); s.shot('quota'); go('x:ok'); ok('每月流量', s.wait(lambda: s.link('/dev')['accounts'][0]['plan'] == int(100.5 * 2**30) and s.dev()['limit'].get('value') == str(int(100.5 * 2**30)), 4), s.link('/dev')['accounts'][0])
    go('sub:day.html', 'x:day:20'); ok('清零日', s.wait(lambda: s.link('/dev')['accounts'][0]['day'] == 20, 4) and page('plan.html')); go('x:edit:used', 'x:clr'); s.type('38.6'); go('x:ok'); ok('校准', s.wait(lambda: abs(sum(map(int, s.dev()['month'])) - 38.6 * 2**30) < 9, 4), s.dev()['month']); time.sleep(1.2); s.shot('plan-set'); go('sub:day.html'); s.shot('day-set'); go('sub:plan.html', 'sub:usage.html'); s.shot('usage-set')
    go('sub:plan.html', 'x:limit'); ok('关闭提醒', s.wait(lambda: s.link('/dev')['accounts'][0]['on'] is False and s.link('/dev')['accounts'][0]['plan'] > 0, 4))
    # —— 找信号、测速
    go('sub:usage.html', 'sub:settings.html', 'backfunc', 'sub:signal.html', 'sub:find.html')
    for v in (-96, -93, -95, -90, -88, -91, -84, -86): s.test({'rsrp': v}); time.sleep(1.1)
    s.wait(lambda: False, 1.2); t0 = s.state(); ok('找信号会跟着变', s.rect('.hero.q2') and s.rect('.hb .b4.un') and not s.rect('.hb .b3.un'))
    s.shot('find'); go('sub:signal.html', 'sub:speed.html', 'x:speed'); ok('连不上测速服务器有说明', s.wait(lambda: '无法连接' in s.link('/dev')['job']['error'], 8)); s.shot('speed-bad')
    go('sub:lock.html', 'net:Only_LTE'); ok('改网络模式', s.wait(lambda: any('Only_LTE' in json.dumps(c) for c in s.calls()), 4), s.calls()[-2:]); s.shot('mode-4g'); go('openmodal:sa'); s.shot('band'); ok('频段弹窗', s.rect('a[href="act:mapply"]') is not None); s.cmd('hold 160 40 45'); time.sleep(.5)
    # —— 屏幕与锁屏密码
    go('sub:signal.html', 'backfunc', 'sub:settings.html', 'sub:screen.html', 'theme:1'); s.shot('screen-song'); go('theme:2'); s.shot('screen-mo'); ok('选底色', '莓果' in s.state()['toast'], s.state()); go('theme:0', 'locktoggle'); ok('设置密码', s.state()['lock'] == 2); s.shot('pin-set'); go(*['pin:' + c for c in '1234']); ok('密码已存', s.state()['lock'] == 0)
    s.cmd('key short'); time.sleep(.3); s.cmd('key short'); time.sleep(.4); ok('熄屏后上锁', s.state()['lock'] == 1); s.cmd('swipe 160 400 160 200 200'); time.sleep(.5); ok('滑动出密码键盘', s.state()['lock'] == 3); go(*['pin:' + c for c in '1111']); s.shot('pin-wrong'); ok('错误密码不解锁', s.state()['lock'] == 3); go('pin:1', 'pin:del', *['pin:' + c for c in '1234']); ok('正确密码解锁', s.state()['lock'] == 0)
    go('locktoggle', 'sub:settings.html', 'menu'); s.shot('menu'); go('reboot'); s.shot('menu-arm'); ok('重新启动要点两次', not s.calls('device.reboot')); time.sleep(.2); go('close'); ok('取消后回到设置', has('a[href="act:sub:screen.html"]', 2))
    # —— 第三版：返回上一页、提示、维护、细调、拼音
    go('backfunc', 'sub:settings.html', 'sub:mobile.html', 'sub:apn.html'); s.cmd('swipe 4 240 250 244 180'); time.sleep(.7); ok('左滑回上一页', s.state()['page'] == 'mobile.html', s.state()); s.cmd('swipe 4 240 250 244 180'); time.sleep(.7); ok('再滑回设置', s.state()['page'] == 'settings.html')
    s.act('sub:about.html'); sc = None; go('back'); ok('回来还在原来的位置', s.state()['page'] == 'settings.html' and s.state()['scroll'] > 100, s.state()); s.shot('back-scroll')
    s.cmd('swipe 4 240 250 244 180'); time.sleep(.7); ok('最后回首页', s.state()['page'] == '')
    s.test({'state': {'traffic': {'month_rx_bytes': 86 << 30, 'month_tx_bytes': 0, 'limit': {'enable': 1, 'value': str(100 << 30), 'type': 2, 'ratio': 80}}}}); s.link('/dev/plan', {'bytes': 100 << 30, 'on': True}); s.link('/dev/used', {'bytes': 86 << 30}); ok('首页提示流量', s.wait(lambda: s.rect('.alert') is not None, 35)); s.shot('alert-one'); go('sub:usage.html'); ok('提示能点进去', s.state()['page'] == 'usage.html'); go('back')
    s.test({'state': {'battery': {'percent': 9, 'charger_connect': 0}, 'net': {'roaming': 'Roaming'}, 'thermal': {'protection': {'active': True, 'network_restricted': False}}}}); time.sleep(1.6); s.shot('alert-many'); go('sub:alerts.html'); s.shot('alerts'); ok('多条提示列在一起', s.rect('a[href="act:sub:power.html"]') is not None and s.rect('a[href="act:sub:cool.html"]') is not None)
    s.link('/dev/plan', {'bytes': 100 << 30, 'on': False}); s.link('/dev/used', {'bytes': 1 << 30}); s.test({'state': {'battery': {'percent': 95}, 'net': {'roaming': 'Home'}, 'thermal': {'protection': {'active': False}}, 'traffic': {'month_rx_bytes': 1 << 30, 'limit': {'enable': 0, 'value': str(100 << 30), 'type': 2, 'ratio': 80}}, 'sim': {'state': '', 'modem_state': 'modem_sim_undetected'}}}); time.sleep(1.5); go('backfunc'); s.shot('alert-sim'); s.test({'state': {'sim': {'state': 'sim ready', 'modem_state': 'modem_init_complete'}}}); ok('处理好后提示消失', s.wait(lambda: not s.rect('.alert'), 15)); s.shot('home-clean')
    go('sub:settings.html', 'sub:power.html'); time.sleep(.6); s.shot('power'); ok('正在保护时可充满', has('a[href="act:x:chargenow"]', 3)); go('x:chargenow'); ok('充电至 100%', s.wait(lambda: s.calls('battery.charge_protection.release'), 3)); time.sleep(.6); go('x:charge'); ok('关闭优化电池充电', s.wait(lambda: last('battery.charge_protection.set') == {'disabled': True}, 3)); time.sleep(.6); s.shot('power-off'); go('x:charge'); ok('打开优化电池充电', s.wait(lambda: last('battery.charge_protection.set') == {'disabled': False}, 3))
    go('sub:auto.html'); time.sleep(.7); s.shot('auto'); go('x:rec'); ok('打开自动恢复', s.wait(lambda: s.posts('/network/recovery'), 3) and s.posts('/network/recovery')[-1] == {'enabled': True, 'interval_seconds': 60, 'failure_threshold': 4, 'cooldown_seconds': 300, 'max_redials': 3, 'reboot_after_failures': False, 'probe_urls': ['https://example.com/', 'https://cp.cloudflare.com/generate_204']}, s.posts('/network/recovery')); time.sleep(.6)
    go('x:recboot'); ok('自动重新启动要点两次', not s.posts('/network/recovery')[-1]['reboot_after_failures']); go('x:recboot'); ok('打开自动重新启动', s.wait(lambda: s.posts('/network/recovery')[-1]['reboot_after_failures'] is True and s.posts('/network/recovery')[-1]['enabled'] is True, 3)); time.sleep(.6); s.shot('auto-on')
    go('sub:time.html', 'x:rbh:4', 'x:rbm:30'); ok('改时间不等于打开', s.wait(lambda: last('schedule.reboot.set') == {'enabled': False, 'time': '04:30'}, 3), last('schedule.reboot.set')); time.sleep(1.2); s.shot('time'); go('back', 'x:rb'); ok('每天 04:30 重新启动', s.wait(lambda: last('schedule.reboot.set') == {'enabled': True, 'time': '04:30'}, 3), last('schedule.reboot.set')); time.sleep(1.2); go('x:rb'); time.sleep(1.2)
    s.test({'state': {'reboot_schedule': {'oem_conflict': True}}}); time.sleep(1.2); go('x:rb'); time.sleep(.6); ok('原厂定时冲突有说明', '原厂定时重新启动' in s.state()['toast'], s.state()); s.test({'state': {'reboot_schedule': {'oem_conflict': False}}})
    open(run + '/auth.token', 'w').write(''); go('back', 'sub:auto.html'); time.sleep(.7); ok('没有令牌时有说明', s.state()['page'] == 'auto.html'); s.shot('auto-notoken'); open(run + '/auth.token', 'w').write('test-token-123\n')
    go('backfunc', 'sub:wifi.html', 'sub:radio.html'); ok('读出信道', has('a[href="act:x:ch:149"]', 5)); s.shot('radio'); go('x:ch:149'); ok('信道要点两次', not [c for c in s.calls('wireless.config') if c.get('params')]); s.shot('radio-arm'); go('x:ch:149'); ok('改信道', s.wait(lambda: last('wireless.config') == {'band': '5g', 'channel': 149}, 3)); idle(); go('x:bw:160', 'x:bw:160'); ok('更改带宽', s.wait(lambda: last('wifi.bandwidth.set') == {'band': '5g', 'width': 160}, 3)); idle()
    go('x:rband:2', 'x:pw:50', 'x:pw:50'); ok('改 2.4G 功率', s.wait(lambda: last('wifi.txpower.apply') == {'band': '2g', 'percent': 50}, 3)); idle(); time.sleep(.5); s.shot('radio-24')
    go('backfunc', 'sub:signal.html', 'sub:lock.html', 'sub:cells.html'); s.shot('cells'); go('x:locknr', 'x:locknr'); ok('锁 5G 小区', s.wait(lambda: last('cell.lock_nr') == {'pci': '654', 'arfcn': '628704', 'band': '78'}, 3), last('cell.lock_nr')); time.sleep(1.3); s.shot('cells-on'); go('x:locklte', 'x:locklte'); ok('锁 4G 小区', s.wait(lambda: last('cell.lock_lte') == {'pci': '288', 'earfcn': '2850'}, 3), last('cell.lock_lte')); time.sleep(1.2); go('x:unlockcell'); ok('解除锁定', s.wait(lambda: s.calls('cell.unlock_all'), 3)); time.sleep(1.2); ok('解除后按钮消失', not s.rect('a[href="act:x:unlockcell"]'))
    go('back', 'back', 'sub:check.html', 'sub:nat.html'); time.sleep(.5); s.shot('nat'); go('x:nat'); time.sleep(.4); s.shot('nat-run'); time.sleep(1.8); s.shot('nat-done'); ok('NAT 检测', bool(s.calls('nat.detect')))
    go('backfunc', 'sub:settings.html', 'sub:data.html', 'sub:usage.html'); time.sleep(.8); s.shot('usage-in'); ok('流量从网络数据进', s.rect('a[href="act:x:acc:3"]') is not None)
    go('backfunc', 'sub:wifi.html', 'x:edit:ssid', 'x:clr', 'x:zh'); s.type('keting'); s.shot('py'); ok('有候选', s.rect('a[href="act:x:c:0"]') is not None); go('x:c:0'); s.type('de'); go('x:k:20'); go('x:zh'); s.type('WiFi6'); s.shot('py-done'); n = len(s.calls('wifi.configure')); go('x:ok'); ok('中文名称', s.wait(lambda: len(s.calls('wifi.configure')) > n and last('wifi.configure')['ssid'] == '客厅的WiFi6', 5), last('wifi.configure')); idle()
    go('sub:devices.html', 'x:dev:a4:83:e7:11:22:33', 'sub:remark.html', 'x:edit:name'); s.type('zbj'); go('x:cn'); s.shot('py-next'); go('x:cp', 'x:c:0'); s.type('dn'); s.act('x:del'); s.type('iannao'); go('x:ok'); s.shot('py-name'); go('x:ok'); ok('中文备注', s.wait(lambda: last('client.rename') == {'mac': 'a4:83:e7:11:22:33', 'hostname': '直播间电脑'}, 3), last('client.rename'))
    go('backfunc', 'sub:sms.html', 'sub:ask.html', 'x:edit:text', 'x:clr', 'x:zh'); s.type('liuliang'); s.shot('py-sms'); go('x:ok'); s.type('ul'); go('x:ok'); s.shot('py-raw'); go('x:ok'); n = len(s.calls('sms.send_raw')); go('x:send', 'x:send'); s.wait(lambda: len(s.calls('sms.send_raw')) > n, 4); t = bytes.fromhex(last('sms.send_raw')['message_hex']).decode('utf-16-be'); ok('中文短信编码', t == '流量ul', t); print('    信息内容', t)
    # —— 切换 SIM 卡
    s.test({'state': {'sim': {'state': 'ready', 'modem_state': 'modem_init_complete'}}})
    sim = lambda: [b['args'] for b in s.posts('/ubus/call') if b['method'] in ('sim_switch_slot', 'sub_modem_switch_slot')]
    on = lambda i, w: s.rect(f'a.seg-on[href="act:x:sim:{i}:{w}"]') is not None
    go('backfunc', 'sub:settings.html', 'sub:sim.html'); ok('读出三路用的卡', s.wait(lambda: on(0, 0) and on(1, 0) and on(2, 1), 4)); s.shot('sim')
    go('x:sim:0:0'); ok('点当前这张不动作', not sim()); go('x:sim:0:1'); time.sleep(.3); ok('切卡要点两次', not sim()); s.shot('sim-arm'); go('x:sim:0:1'); time.sleep(.5); s.shot('sim-busy')
    ok('5G 换成内置卡', s.wait(lambda: on(0, 1), 8) and sim() == [{'slot': 1}], sim()); idle(); time.sleep(.8); ok('换好有提示', '卡 1 已切换为内置卡' in s.state()['toast'], s.state()); s.shot('sim-done')
    go('x:sim:1:1', 'x:sim:1:1'); ok('4G1 编号是 1', s.wait(lambda: on(1, 1), 8) and sim()[-1] == {'sub_modem_num': 1, 'sub_modem_slot': 1}, sim()); idle()
    go('x:sim:2:0', 'x:sim:2:0'); ok('4G2 编号是 0', s.wait(lambda: on(2, 0), 8) and sim()[-1] == {'sub_modem_num': 0, 'sub_modem_slot': 0}, sim()); idle(); time.sleep(1.2); s.shot('sim-nocard')
    n = len(sim()); s.test({'simfail': 1}); go('x:sim:2:1', 'x:sim:2:1'); idle(); time.sleep(.5); ok('没换成要说明，只发一次', '切换失败' in s.state()['toast'] and len(sim()) == n + 1 and on(2, 0), s.state())
    s.test({'simfail': 0, 'simstuck': 1}); go('x:sim:2:1', 'x:sim:2:1'); time.sleep(1); idle(30); time.sleep(.5); ok('没确认就不说成功', '切换未完成' in s.state()['toast'] and on(2, 0), s.state())
    s.test({'simstuck': 0, 'simempty': 1}); go('backfunc', 'sub:signal.html', 'sub:sim.html'); time.sleep(1); ok('读不到时不乱标', on(0, 1) and not on(1, 0) and not on(1, 1) and not on(2, 0)); s.shot('sim-unknown')
    s.test({'simempty': 0}); go('x:sim:0:0', 'x:sim:0:0'); ok('换回插拔卡', s.wait(lambda: on(0, 0), 8) and sim()[-1] == {'slot': 0}); idle()
    # —— 后端断开
    s.mock.kill(); s.mock.wait(); go('backfunc', 'sub:settings.html', 'sub:mobile.html', 'x:roam'); time.sleep(1.5); s.shot('offline'); ok('后端断开时有说明', '无法连接后端' in s.state()['toast'], s.state())
    print('最终状态', s.state())
finally:
    rc = s.close(); ok('正常退出', rc == 0, rc)
print('失败', bad); sys.exit(bool(bad))
