"""后台每一页打开一次，电脑和手机两种宽度：没有报错、没有读不出来的、没有超出屏幕。pages.py 电脑版linkd [截图目录]；PART=0..2 只跑一种（深色电脑、浅色电脑、手机），可以分开同时跑"""
import os, re, sys
from playwright.sync_api import sync_playwright
from sim import R, Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
NAMES = ['home'] + re.findall(r"\['([a-z]+)', '[^']+', '[a-z]+'(?:, '[a-z]+')?\]", next(l for l in open(R + '/admin/www/core.js') if l.startswith('const NAV')) + ''.join(l for l in open(R + '/admin/www/core.js') if l.startswith("  ['")))
NAMES += [k + '/' + p for k, l in re.findall(r"^tabbed\('(\w+)', \[(.*)\]\);", ''.join(open(f'{R}/admin/www/page-{f}.js').read() for f in ('data', 'check')), re.M) for p in re.findall(r"\['(\w+)'", l)[1:]]     # 一页里的其他几块
OLD = {'claude': 'ai', 'status': 'ai', 'score': 'query', 'whois': 'query', 'webrtc': 'leak', 'ping': 'reach', 'cf': 'myip', 'month': 'traffic'}
with Sim(sys.argv[1]) as port, sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-proxy-server'])
    for w, h, dark in [x for i, x in enumerate(((1360, 900, 1), (1360, 900, 0), (390, 800, 1))) if os.environ.get('PART', str(i)) == str(i)]:
        g = b.new_context(viewport={'width': w, 'height': h}, locale='zh-CN').new_page(); er = []
        g.on('pageerror', lambda e: er.append(str(e))); g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','%s')" % ('dark' if dark else 'light')); g.goto(f'http://127.0.0.1:{port}/admin/'); g.wait_for_timeout(1200)
        for n in NAMES:
            er.clear(); g.evaluate("n=>{location.hash='#/'+n}", n.split('/')[-1])
            try: g.wait_for_function("()=>document.querySelector('h1')&&!/正在载入/.test(document.body.innerText)", timeout=12000)
            except Exception: er.append('还在读取')
            g.wait_for_timeout(300); t = g.inner_text('body')
            if g.evaluate('()=>document.documentElement.scrollWidth>innerWidth+1'): er.append('超出屏幕')
            if m := re.search(r'.{0,20}(undefined|NaN|\[object).{0,20}', t): er.append(m[0])
            if OUT: os.makedirs(OUT, exist_ok=True); g.screenshot(path=f'{OUT}/{n.replace(chr(47), chr(45))}-{w}.jpg', type='jpeg', full_page=True)
            bad += bool(er); print('失败' if er else '通过', w, n, *er[:2])
        for a, k in OLD.items():     # 以前的网址还认得，切换也停在那一块
            g.evaluate("n=>{location.hash='#/'+n}", a); g.wait_for_timeout(350); c = g.evaluate("()=>[location.hash,document.querySelector('.side .nv.on')?.dataset.a,[...document.querySelectorAll('main .seg .on')].map(x=>x.dataset.a)]"); y = c[0] == '#/' + k and c[1] == 'go:' + k and f't_{k}:{a}' in str(c[2]); bad += not y; print('通过' if y else '失败', w, '旧网址', a, '' if y else c)
    b.close()
print('失败', bad); sys.exit(bool(bad))
