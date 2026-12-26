"""分页：把每一页的数据灌到最多，看长列表分了页、页面不再很长，翻页、选中、筛选都对。paging.py 电脑版linkd [截图目录]；PART=0 电脑，1 手机，可以同时跑"""
import copy, json, os, re, sys, time
from urllib.parse import urlparse, parse_qs
from playwright.sync_api import sync_playwright
from sim import R, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0; now = int(time.time())
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:400], flush=True)
mac = lambda i: '02:00:00:00:%02x:%02x' % (i // 256, i % 256)
SITES = [dict(name=f'site{i:03}.example.com', down=(120 - i) * 9e6, up=(120 - i) * 1e6, share=(120 - i) / 1.2) for i in range(120)]
def fat(path, q, j):                                   # 设备真的会存到的最多的条数
    p = q.get('part', [''])[0]
    if path == '/admin/state' and isinstance(j.get('clients'), dict):
        b = (j['clients'].get('list') or [{}])[0]; j['clients']['list'] = [dict(b, mac=mac(i), name=f'设备 {i + 1}', ip=f'192.168.0.{i + 10}') for i in range(40)]; j['clients']['blocked'] = [mac(900 + i) for i in range(14)]
    elif p == 'rank': j['devices'] = [dict(mac=mac(i), name=f'设备 {i + 1}', down=(64 - i) * 1e8, up=(64 - i) * 1e7, share=(64 - i) / 2, capped=0) for i in range(64)]
    elif p == 'sites': j.update({k: SITES for k in ('today', 'yday', 'month', 'total')})
    elif p == 'quality': j['outages'] = [dict(id=('5G', '4G1', '4G2')[i % 3], start=now - i * 9000, end=now - i * 9000 + 90, going=0, why='信号弱', rsrp=-112) for i in range(200)]
    elif p == 'cells': b = (j.get('cells') or [None])[0]; j['cells'] = [dict(b, pci=i, cell=1000 + i, id='5G') for i in range(60)] if b else []
    elif p == 'speeds': j['list'] = [dict(id=('5G', '4G1', '4G2')[i % 3], at=now - i * 4000, down=300 + i, up=40, ping=20, used=5e7, server='cloudflare', full=0) for i in range(120)]
    elif p == 'month' and 'devices' in j: j['devices'] = [dict(mac=mac(i), name=f'设备 {i + 1}', down=1e9, up=1e8, share=2) for i in range(40)]; j['sites'] = SITES[:40]
    elif path == '/dev/log': j['log'] = [dict(t=now - i * 700, text=('5G 切换基站' if i % 2 else '设备 3 暂停上网') + f' {i}') for i in range(200)]
    elif path == '/admin/dns': j['asked'] = [dict(t=now - i, ip='192.168.0.10', name=f'q{i}.example.com', by='x' if i % 4 == 0 else 'f', ans='203.0.113.9') for i in range(200)]
    elif path == '/admin/ips': j['list'] = [dict(t=now - (90 - i) * 40000, way=i % 4, ip=f'203.0.113.{i}', loc='HK', colo='HKG', ms=30) for i in range(90)]
    elif path == '/admin/own': j.update(block=[f'b{i}.example.com' for i in range(30)], allow=[f'a{i}.example.com' for i in range(9)])
    elif path == '/admin/keys': j['keys'] = [dict(name=f'钥匙 {i}', tail='••••' + str(i), ro=i % 2, used=0, made=now) for i in range(16)]
    elif path == '/admin/core': j['files'] = [dict(name=f'rules/{i}.mrs', size=90000, at=now) for i in range(40)]
    elif path == '/admin/sys' and j.get('ifs'): j['ifs'] = [dict(j['ifs'][0], name=f'if{i}') for i in range(26)]; j['procs'] = [dict(pid=i, name=f'proc{i}', cpu=1.0, rss=1e7 - i) for i in range(20)]
    elif path == '/care' and j.get('devices') is not None:
        b = (j['devices'] or [{}])[0]; j['devices'] = [dict(b, mac=mac(i), name=f'设备 {i + 1}', ip=f'192.168.0.{i + 10}', set=i < 18, quota=60, used=20, bonus=0, off=0, why='') for i in range(40)]
        if isinstance(j.get('block'), dict): j['block']['on'] = True
    elif path == '/proxy': j.update(state='on', on=True, installed=True, chosen='自动', now='日本 07', nodes=[dict(name=f'{("日本", "香港", "美国")[i % 3]} {i:02}', type='ss', ms=40 + i) for i in range(90)], subs=[dict(name=f'订阅 {i}', host='sub.example.com', count=30) for i in range(9)])
    elif path == '/proxy/rp/conns': j.update(on=True, active=300, conns=[dict(t=now - i, device=f'设备 {i % 9}', mac=mac(i % 9), ip='192.168.0.10', dst=f'c{i}.example.com:443', net='TCP', rule='国外名单', index=3, ok=i % 11 > 0, via='5G' if i % 2 else '4G1', live=i < 90, up=1000, down=90000, error='超时') for i in range(300)])
    elif path == '/proxy/rp' and j.get('rules') is not None: j['rules'] = [dict(type='DOMAIN-SUFFIX', value=f'r{i}.example.com', to='DIRECT', hits=i, off=False) for i in range(140)] + [r for r in j['rules'] if r['type'] == 'FINAL']; j['groups'] = [dict(copy.deepcopy(j['groups'][0]), name=f'策略组 {i}') for i in range(15)] if j.get('groups') else []
    elif path == '/split': j.update(mode='kind', made=True)
    elif path == '/sms' and j.get('list'): j['list'] = [dict(j['list'][0], id=i, card='5G', num='10010' if i % 3 else '10086', unread=0, text=f'短信 {i}', date=f'12-{28 - i // 8:02} 10:{i % 60:02}') for i in range(160)]
    elif path == '/admin/prefs': j['whois'] = [dict(t=now, q=f'w{i}.com', k='域名') for i in range(30)]
    return j
def route(r):
    u = urlparse(r.request.url)
    if r.request.method != 'GET' or u.path.startswith('/admin/') and '.' in u.path or u.path == '/admin/': return r.continue_()
    try: a = r.fetch(); j = a.json()
    except Exception: return r.continue_()
    try: j = fat(u.path, parse_qs(u.query), j)
    except Exception as e: print('灌数据出错', u.path, repr(e))
    r.fulfill(response=a, json=j)
S = ''.join(open(f'{R}/admin/www/{f}').read() for f in ('core.js', 'page-data.js', 'page-check.js'))
NAV = S[S.index("const NAV"):S.index("const PAGES")]
NAMES = ["home"] + re.findall(r"\['([a-z]+)', '[^']+', '[a-z]+', '[a-z]+'\]", NAV) + [p for l in re.findall(r"^tabbed\('\w+', \[(.*)\]\);", S, re.M) for p in re.findall(r"\['(\w+)'", l)[1:]]
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server'])
    for w, h, most in [x for i, x in enumerate(((1360, 900, 1500), (390, 800, 2600))) if os.environ.get('PART', str(i)) == str(i)]:
        g = b.new_context(viewport={'width': w, 'height': h}, locale='zh-CN').new_page(); er = []; g.on('pageerror', lambda e: er.append(str(e))); g.on('console', lambda m: m.type == 'error' and 'TypeError' in m.text and er.append(m.text)); g.route('**/*', route)
        g.add_init_script("sessionStorage.setItem('tf.token','test-token-123')"); g.goto(f'http://127.0.0.1:{port}/admin/'); g.wait_for_timeout(1500); tall = []
        def to(n, ms=450): g.evaluate("n=>open(n)", n); g.wait_for_timeout(ms)
        for n in NAMES:
            er.clear(); to(n); ks = g.evaluate("()=>[...document.querySelectorAll('.secs .seg button')].map(x=>x.dataset.a)") or ['']
            for i, k in enumerate(ks):
                if i: g.evaluate("a=>{const [,k,v]=a.split(':');DO.v(k,v)}", k); g.wait_for_timeout(200)
                try: g.wait_for_function("()=>!/正在载入/.test(document.querySelector('main').innerText)", timeout=9000)
                except Exception: er.append('还在载入 ' + k)
                t = g.inner_text('body'); hh = g.evaluate('()=>document.documentElement.scrollHeight'); tag = n + ('-' + k.split(':')[-1] if k else '')
                if g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1'): er.append('超出屏幕 ' + tag)
                if m := re.search(r'.{0,20}(undefined|NaN|\[object|页面加载失败).{0,20}', t): er.append(m[0])
                if OUT: os.makedirs(OUT, exist_ok=True); g.screenshot(path=f'{OUT}/{tag}-{w}.jpg', type='jpeg', full_page=True)
                tall.append((hh, tag, g.locator('.pgr').count()))
            ok(f'{w} {n}', not er, er)
        tall.sort(reverse=True); print('最高的', tall[:14]); ok(f'{w} 每页都不太长', tall[0][0] <= most, tall[:6])
        # 翻页
        first = lambda s='main': g.inner_text(f'{s} tbody tr:first-child td:nth-child(2)'); nav = lambda t: (g.click(f'.pgr button[aria-label="{t}"]'), g.wait_for_timeout(120)); cur = lambda: g.inner_text('.pgr button.on')
        to('conns'); g.evaluate("()=>DO.cstop()"); g.wait_for_timeout(200); n0 = g.inner_text('main tbody'); nav('下一页'); ok('翻到第二页', cur() == '2' and g.inner_text('main tbody') != n0 and g.locator('main tbody tr').count() == 10, cur())
        nav('第 30 页'); ok('最后一页', cur() == '30' and g.is_disabled('.pgr button[aria-label="下一页"]')); g.wait_for_timeout(4500); ok('自动刷新后还在这一页', cur() == '30')
        g.click('main tbody tr >> nth=3'); g.wait_for_timeout(200); ok('选中一条，不跳走', cur() == '30' and '命中说明' in g.inner_text('main')); nav('第 1 页'); ok('选中后还能翻走', cur() == '1')
        g.click('[data-a="v:cw:0"]'); g.wait_for_timeout(150); ok('换筛选回到第一页', cur() == '1' and '共 300' not in g.inner_text('.pgr'))
        to('split'); g.evaluate("()=>DO.v2rule(57)"); g.wait_for_timeout(400); ok('从别处打开第 58 条规则，翻到它那页', g.locator('.pgr button.on').first.inner_text() == '6' and g.locator('tr.on').count() == 1, g.locator('.pgr button.on').all_inner_texts())
        to('devices'); nav('第 4 页') if g.locator('.pgr button[aria-label="第 4 页"]').count() else None; y = g.evaluate("()=>{const c=[...document.querySelectorAll('.card')].find(c=>c.querySelector('.pgr'));return Math.round(c.getBoundingClientRect().top)}"); ok('翻页后看得到这张卡片的开头', y >= -1 and y < h, y)
        to('home'); to('devices'); ok('再打开时从第一页看起', cur() == '1'); to('home'); g.click('[data-a="v:s_home:use"]'); g.wait_for_timeout(200); g.click('[data-a="go:quality/out"]'); g.wait_for_timeout(500); ok('总览的“断网记录”直接到那一块', g.locator('.secs .on').inner_text() == '断网与 NAT' and '断网记录' in g.inner_text('main'))
        to('sms'); g.click('.msg >> nth=5'); g.wait_for_timeout(200); ok('短信选中', g.locator('.msg.on').count() == 1 and g.locator('.msg').count() == 8, g.locator('.msg').count())
        to('month', 900); g.evaluate("()=>{window.print=()=>{window.n_=document.querySelectorAll('main tbody tr').length}}"); a = g.locator('main tbody tr').count(); g.evaluate("()=>DO.print()"); c = g.evaluate('()=>window.n_'); ok('月报打印全部', c == 80 and '每天' in g.inner_text('main'), (a, c)); g.wait_for_timeout(100); ok('打印后恢复', g.locator('main tbody tr').count() == a)
    b.close()
print('失败', bad); sys.exit(bool(bad))
