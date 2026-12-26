#!/usr/bin/env python3
"""网页后台：三张卡的网络选择和 APN。   modnet.py 电脑版linkd [截图目录]"""
import json, os, sys, urllib.request
from playwright.sync_api import sync_playwright
from sim import Sim
OUT = sys.argv[2] if len(sys.argv) > 2 else ''; bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + n, '' if c else str(x)[:500], flush=True)
with Sim(sys.argv[1]) as port, sync_playwright() as pw:
    b = pw.chromium.launch(args=['--no-proxy-server'])
    g = b.new_context(viewport={'width': 1360, 'height': 900}, locale='zh-CN').new_page(); er = []; g.on('pageerror', lambda e: er.append(str(e)))
    g.add_init_script("sessionStorage.setItem('tf.token','test-token-123');localStorage.setItem('tf.theme','%s')" % os.environ.get('THEME', 'dark')); g.goto(f'http://127.0.0.1:{port}/admin/#/sim/mobile')
    get = lambda q: json.load(urllib.request.urlopen(f'http://127.0.0.1:{port}{q}', timeout=30)); sel = lambda i: get('/dev')['selects'][i]; apn = lambda c: get('/dev/apn?card=' + c)
    def shot(n):
        if OUT: os.makedirs(OUT, exist_ok=True); g.wait_for_timeout(250); g.screenshot(path=f'{OUT}/{n}.png')
    tap = lambda a: g.locator(f'[data-a="{a}"]').last.click(timeout=9000); yes = lambda: g.click('.dlg [type=submit]')
    def title(t, ms=40000):
        try: g.wait_for_function("t=>document.querySelector('.dlg h2')?.textContent.includes(t)", arg=t, timeout=ms); return True
        except Exception: return False
    def says(t, ms=60000):
        try: g.wait_for_function("t=>document.querySelector('#toast').textContent.includes(t)", arg=t, timeout=ms); return True
        except Exception: return False
    fill = lambda k, v: g.fill(f'.dlg [data-f="{k}"]', v)
    idle = lambda: g.wait_for_function('()=>!busy', timeout=60000)
    g.wait_for_function("()=>document.querySelector('[data-a=netscan]')&&X.dev?.selects", timeout=15000)
    tap('netscan'); ok('先问哪张卡', title('网络选择')); g.select_option('.dlg [data-f="s"]', '1'); shot('nets-ask'); yes(); ok('说的是卡 2', title('搜索网络') and '卡 2 将断开 1 至 3 分钟' in g.inner_text('.dlg')); yes(); ok('卡 2 的列表', title('卡 2 运营商网络') and not sel(0)['list']); shot('nets-2')
    g.click('.dlg .rads label:nth-child(3)'); yes(); ok('卡 2 手动注册', says('已注册') and sel(1)['manual'] == 1 and sel(0)['manual'] != 1, get('/dev')['job']); idle(); g.wait_for_timeout(300)
    tap('netscan'); title('网络选择'); shot('nets-ask-manual'); g.select_option('.dlg [data-f="s"]', '1'); yes(); title('卡 2 运营商网络'); g.click('.dlg .rads label:nth-child(1)'); yes(); ok('恢复自动', says('已恢复自动选网') and sel(1)['manual'] == 0); idle()
    tap('apn'); title('蜂窝数据网络'); yes(); ok('卡 1 的 APN', title('卡 1 的 APN') and not g.locator('[data-a^="apndel"]').count()); shot('apn-1'); g.click('.dlg [data-no]')
    g.evaluate('DO.apn(201)'); ok('卡 2 的 APN', title('卡 2 的 APN')); shot('apn-2'); g.click('.dlg [data-a="apnedit"]'); title('添加 APN'); fill('n', '公司专网'); fill('a', 'corp.iot'); fill('u', 'joe'); fill('p', 'S3cret'); g.select_option('.dlg [data-f="h"]', '2'); shot('apn-2-add'); yes()
    ok('添加后回到列表', title('卡 2 的 APN') and [(x['name'], x['user'], x['has_pass'], x['auth']) for x in apn('4G1')['list']][1:] == [('公司专网', 'joe', True, 2)], apn('4G1')); shot('apn-2-two'); ok('卡 3 没有跟着变', len(apn('4G2')['list']) == 1)
    tap('apnuse:a2'); title('切换 APN'); yes(); ok('启用', says('APN 已切换') and apn('4G1')['on'] == 'a2', get('/dev')['job']); idle(); g.evaluate('DO.apn(201)'); title('卡 2 的 APN'); shot('apn-2-on'); ok('使用中的不能删', not g.locator('[data-a="apndel:a2"]').count())
    tap('apndel:a1'); title('删除'); yes(); ok('删除后回到列表', title('卡 2 的 APN') and [x['id'] for x in apn('4G1')['list']] == ['a2'], apn('4G1')); tap('apnuse:'); title('切换 APN'); yes(); ok('换回自动', says('APN 已切换') and (idle() or 1) and apn('4G1')['on'] == '')
    ok('页面没有报错', not er, er); b.close()
print('失败', bad); sys.exit(bool(bad))
