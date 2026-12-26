"""后台的分流页和短信页，一步步点一遍。split.py 电脑版linkd [截图目录 [mihomo]]
没有 mihomo 时只查短信、个别设备和平摊；有的话要在自己的网络里跑（unshare -n，里面有 br-lan），按去向分也查。"""
import copy, json, os, sys, time, urllib.parse, urllib.request
os.environ['LINK_BLOCK_ADS'] = os.environ['LINK_BLOCK_BAD'] = 'file:///nonexistent'
from playwright.sync_api import sync_playwright
from sim import C, D, P, R, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; MI = sys.argv[3] if len(sys.argv) > 3 else ''; bad = 0; no = urllib.request.build_opener(urllib.request.ProxyHandler({}))
A, B, TV = 'a4:83:e7:11:22:33', '32:03:f1:e9:5c:ab', 'aa:bb:cc:00:11:22'
LAN = [{'mac': A, 'name': 'MacBook Pro', 'ip': '192.168.0.102'}, {'mac': B, 'name': 'iPhone 17', 'ip': '192.168.0.100'}, {'mac': TV, 'name': '客厅电视', 'ip': '192.168.0.115'}]
CARDS = copy.deepcopy(json.load(open(R + '/prog/tests/ui/sample_state_mu5252.json'))['modems']); CARDS[1]['net'].update(operator='CHINA MOBILE', plmn='46000'); CARDS[2]['net'].update(operator='CHN-CT', plmn='46011')
def ok(n, c, x=''): global bad; bad += not c; print('通过' if c else '失败', n, '' if c else str(x)[:600], flush=True)
def api(path, body=None): return json.load(no.open(urllib.request.Request(f'http://127.0.0.1:{P}{path}', None if body is None else json.dumps(body).encode(), {'authorization': 'Bearer test-token-123'}), timeout=60))
card = lambda **k: json.load(no.open(f'http://127.0.0.1:{C}/dev/' + urllib.parse.quote(json.dumps(k)), timeout=20))
def until(f, s=15):
    e = time.time() + s; r = f()
    while not r and time.time() < e: time.sleep(.3); r = f()
    return r
def free(): until(lambda: not api('/split')['job']['kind'], 90)
def mods(**k): m = card()['mods']; [m[n].update(v) for n, v in k.items()]; card(mods=m)
msgs = lambda c: [m for m in api('/sms')['list'] if m['card'] == c]
with Sim(sys.argv[1], MI) as port, sync_playwright() as p:
    card(clients=LAN); no.open(f'http://127.0.0.1:{D}/test/' + urllib.parse.quote(json.dumps({'state': {'modems': CARDS, 'clients': {'total': 3, 'blocked': [], 'list': LAN}}}))).read()
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server']); er = []
    g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/#/rules'); g.wait_for_timeout(1500)
    txt = lambda: g.inner_text('#main'); act = lambda a: f'[data-a="{a}"]:visible'
    def tap(a): g.locator(act(a)).first.click(); g.wait_for_timeout(250)
    def yes(): g.locator('.dlg [type=submit]').click(); g.wait_for_timeout(300)
    def sees(t, s=20): return until(lambda: t in txt(), s)
    def still(s=90): until(lambda: not g.locator('.busy').count(), s); g.wait_for_timeout(300)
    def shot(n):
        if not OUT: return
        os.makedirs(OUT, exist_ok=True); g.wait_for_timeout(500)
        for w, h, d in ((1360, 900, 'light'), (1360, 900, 'dark'), (390, 844, 'light'), (390, 844, 'dark')):
            g.set_viewport_size({'width': w, 'height': h}); g.evaluate("t=>localStorage.setItem('tf.theme',t)", d); g.wait_for_timeout(250); g.evaluate('paint()'); g.wait_for_timeout(250); g.screenshot(path=f'{OUT}/{n}-{w}-{d}.png', full_page=True)
            if g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1'): ok(f'{n} 在 {w} 宽时没有超出屏幕', False)
        g.set_viewport_size({'width': 1360, 'height': 900}); g.evaluate("t=>localStorage.setItem('tf.theme',t)", 'light'); g.evaluate('paint()')
    ok('以前的“规则分流”网址到了分流页', sees('当前未分流') and g.evaluate('location.hash') == '#/split', txt()[:300]); ok('菜单里只有一个分流', g.locator(act('go:split')).count() == 1 and '规则分流' not in g.inner_text('.side')); shot('split-none')
    # 个别设备
    tap('spdev'); g.select_option('[data-f=m]', TV); g.select_option('[data-f=t]', '4G2'); yes(); still(); ok('选一台设备只走卡 3', [(d['mac'], d['to']) for d in api('/split')['devices']] == [(TV, '4G2')] and sees('客厅电视'), api('/split')['devices'])
    g.evaluate("location.hash='#/devices'"); sees('客厅电视'); ok('设备页也看得到', until(lambda: '卡 3' in g.locator(f'tr[data-a="v:mac:{TV}"]').inner_text()), txt()[:300]); tap('v:mac:' + TV); shot('device')
    g.select_option('[data-c=eg]', ''); still(); ok('改回跟着分流', until(lambda: not api('/split')['devices']), api('/split')['devices'])
    # 平摊
    g.evaluate("location.hash='#/split'"); g.wait_for_timeout(400); tap('spmode:share'); still(); ok('切换为多卡均衡', until(lambda: api('/split')['mode'] == 'share') and sees('各卡分配比例'), txt()[:300]); tap('spby:2'); still(); ok('按设备分', until(lambda: api('/split')['share']['mode'] == 2)); shot('split-share')
    g.evaluate("location.hash='#/home'"); tap('v:s_home:all'); ok('总览写着平摊', sees('均衡'), txt()[:200]); g.evaluate("location.hash='#/split'"); g.wait_for_timeout(300); tap('spmode:none'); still(); ok('不分了', until(lambda: api('/split')['mode'] == 'none') and sees('当前未分流'), txt()[:300])
    if MI:
        free(); api('/proxy/add', {'text': 'ss://YWVzLTI1Ni1nY206cHc=@192.0.2.9:8388#%E9%A6%99%E6%B8%AF%2001\nss://YWVzLTI1Ni1nY206cHc=@192.0.2.10:8388#%E6%97%A5%E6%9C%AC%2002'}); free(); api('/proxy/on', {'on': True}); free()
        api('/split/to', {'set': {'intl': '5G', 'ai': '4G1', 'cn': '4G2'}}); free(); g.reload(); g.wait_for_timeout(1500)
        tap('spmode:kind'); still(); ok('按去向分打开了', until(lambda: api('/split')['mode'] == 'kind' and api('/split')['state'] == 'on', 60) and sees('按应用分流'), api('/split')); until(lambda: next(k for k in api('/split')['kinds'] if k['id'] == 'ai')['now'] == '4G1', 40); g.evaluate('tick(true)'); g.wait_for_timeout(1200); shot('split-kind')
        g.select_option('[data-c="spto:ai"]', '4G2'); still(); ok('AI 换到卡 3', next(k for k in api('/split')['kinds'] if k['id'] == 'ai')['to'] == '4G2', api('/split')['kinds']); ok('写着断线就停用', '断线时停用' in txt())
        g.select_option('[data-c="spto:video"]', '4G1'); still(); g.select_option('[data-c="spto:intl"]', 'proxy'); still(); k = {x['id']: x for x in api('/split')['kinds']}; ok('视频走卡 2，国外走节点', (k['video']['to'], k['intl']['to']) == ('4G1', 'proxy'), k)
        tap('spdev'); g.select_option('[data-f=m]', A); g.select_option('[data-f=t]', '5G'); yes(); still(); g.evaluate('tick(true)'); g.wait_for_timeout(1000); shot('split-kind2')
        g.fill('[name=u]', 'chatgpt.com'); g.locator('[data-s=rptest] button').click(); still(); ok('网址测试说了走哪里', sees('命中规则') and '卡 3' in g.locator('[data-s=rptest]').locator('xpath=..').inner_text(), txt()[-600:])
        g.evaluate("location.hash='#/home'"); ok('总览的“现在怎么走”', sees('当前线路') and until(lambda: '断线时停用' in txt()), txt()[:600]); shot('home-kind')
        g.evaluate("location.hash='#/proxy'"); ok('代理节点页没有范围了', sees('使用节点的流量') and '直连' not in txt().split('节点出站')[0][-200:], txt()[:300])
        out = lambda: api('/proxy')['out']; ok('代理设置里直接选节点出站，默认写着走哪张卡', until(lambda: '默认（卡 ' in g.locator('[data-c=pxout] option').first.inner_text()) and not g.locator('[data-c=pxalt]').count(), g.locator('[data-c=pxout]').inner_text()); shot('proxy')
        g.select_option('[data-c=pxout]', '4G2'); still(); ok('选卡 3', until(lambda: out()['via'] == ['4G2'] and out()['now'] == '4G2', 40), out()); g.evaluate('tick(true)'); g.wait_for_timeout(800); g.select_option('[data-c=pxalt]', '4G1'); still(); ok('备选卡 2', until(lambda: out()['via'] == ['4G2', '4G1']), out()); g.evaluate('tick(true)'); g.wait_for_timeout(800); shot('proxy-out')
        g.evaluate("location.hash='#/home'"); ok('总览写着节点经哪张卡', sees('经卡 3出站') or sees('经卡 3 出站'), txt()[:400]); g.evaluate("location.hash='#/proxy'"); g.wait_for_timeout(400); g.select_option('[data-c=pxout]', ''); still(); ok('恢复默认', until(lambda: out()['via'] == []), out()); g.evaluate('tick(true)'); g.wait_for_timeout(500)
        g.evaluate("location.hash='#/split'"); g.wait_for_timeout(400); tap('spstrict'); still(); ok('打开严格模式', until(lambda: api('/split')['strict'], 40), api('/split')); g.evaluate('tick(true)'); ok('都写成断线时停用', until(lambda: '断线时切换' not in txt()) and '严格模式' in txt(), txt()[:600]); shot('split-strict'); tap('spstrict'); still(); ok('关闭严格模式', until(lambda: not api('/split')['strict'], 40)); g.evaluate('tick(true)')
        g.evaluate("location.hash='#/split'"); tap('spall'); ok('临时全部走节点前说清楚', '使用后请及时关闭' in g.inner_text('.dlg'), g.inner_text('.dlg')); yes(); still(); ok('全部走节点时提醒，一按改回来', sees('临时全部使用节点') and api('/split')['all'], txt()[:300]); shot('split-over'); tap('spall'); still(); ok('改回来了', until(lambda: not api('/split')['over']) and until(lambda: '当前全部' not in txt()))
        tap('v:spt:adv'); ok('规则与策略组', sees('策略组') and '其余流量' in txt(), txt()[:300]); n = api('/split')['rules']; tap('v:rule:new'); g.fill('[name=value]', 'example.com'); g.locator('[data-s=rpsave] .btn.fill').click(); still(); ok('加了一条规则', api('/split')['rules'] == n + 1, api('/split')['rules']); tap('v:rule:0'); shot('split-adv')
        g.evaluate("location.hash='#/conns'"); ok('连接记录开着', sees('条活动连接'), txt()[:200])
        g.evaluate("location.hash='#/rules'"); g.wait_for_timeout(400); tap('v:s_rules:etc'); tap('rpreset'); yes(); still(); ok('恢复默认规则，各走哪里不变', api('/split')['rules'] == n and {x['id']: x['to'] for x in api('/split')['kinds']}['ai'] == '4G2', api('/split'))
        tap('v:spt:'); tap('spmode:none'); ok('关掉前说清楚 AI 会怎样', 'AI 不再固定' in g.inner_text('.dlg')); yes(); still(); ok('关掉了，设置还在', until(lambda: api('/split')['mode'] == 'none') and {x['id']: x['to'] for x in api('/split')['kinds']}['ai'] == '4G2')
    # 短信
    g.evaluate("location.hash='#/home'"); ok('菜单上有没看的条数', until(lambda: n0 if (n0 := g.locator(act('go:sms') + ' em').count()) else 0, 40)); tap('go:sms'); ok('三张卡的短信都在', sees('中国移动') and sees('余额 42.70'), txt()[:400]); shot('sms')
    tap('v:sms:4G1.1'); ok('点开就标成已读', until(lambda: not msgs('4G1')[0]['unread']), msgs('4G1'))
    tap('smsnew:4G1.1'); ok('回复用同一张卡', g.input_value('[data-f=c]') == '1' and g.input_value('[data-f=n]') == '10086'); g.fill('[data-f=t]', 'CXSJLL'); shot('sms-write'); yes(); still(); ok('从卡 2 发出去了', any(m['out'] and m['text'] == 'CXSJLL' and m['num'] == '10086' for m in msgs('4G1')) and sees('发送至 10086'), msgs('4G1'))
    tap('v:smsc:2'); ok('只看卡 3', sees('卡 3 无短信') and '余额 42.70' not in txt(), txt()[:300]); shot('sms-empty'); tap('v:smsc:'); tap('v:s_sms:cmd'); tap('v:smsw:1'); tap('cmd:0'); ok('查询先问，说清用哪张卡', '使用卡 2 发送 CXSJLL 至 10086' in g.inner_text('.dlg'), g.inner_text('.dlg')); g.keyboard.press('Escape')
    tap('v:s_sms:list'); tap('v:sms:4G1.1'); tap('smsdel:4G1.1'); yes(); still(); ok('已删除', until(lambda: not any(m['id'] == 1 for m in msgs('4G1'))), msgs('4G1'))
    tap('smsread'); still(); ok('全部标记为已读', not any(m['unread'] for m in api('/sms')['list']) and until(lambda: '全部标记为已读' not in txt()))
    mods(**{'2': {'down': 1}}); until(lambda: next(c for c in api('/sms')['cards'] if c['card'] == '4G2')['why'], 40); g.evaluate('tick(true)'); ok('读不到时说原因', sees('卡 3 短信无法读取'), txt()[:400]); shot('sms-bad')
    ok('没有报错', not er, er); b.close()
print('失败', bad); sys.exit(bool(bad))
