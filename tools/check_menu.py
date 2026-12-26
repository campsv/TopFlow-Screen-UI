#!/usr/bin/env python3
"""核对菜单：屏幕、App、网页后台的分组、名称和顺序是否一致，搜索里写的页面是否都在，每个子页是否都有入口。改了菜单以后运行一次"""
import glob, os, re, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = 0
rd = lambda p: open(R + '/' + p, encoding='utf-8').read()
def ok(name, c, extra=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ') + name, '' if c else extra)
# 屏幕
scr = []
for t, body in re.findall(r'<div class="group">([^<]+)</div>\s*<div class="grp">(.*?)\n  </div>', rd('prog/ui/subpages/settings.html'), re.S):
    scr.append((t, re.findall(r'<span class="tic[^>]*>[^<]*</span>([^<]+)</a>', body)))
# App
js = rd('app/www/app.js'); menu = js[js.index('const MENU = ['):js.index('const DEEP = [')]; deep = js[js.index('const DEEP = ['):js.index('const doOf')]
app = [(t, re.findall(r"\['([a-z]+:?)', '([^']+)', '([a-z]+)'", l)) for t, l in re.findall(r"^  \['([^']+)', \[(.*)\]\],$", menu, re.M)]
# 后台
core = rd('admin/www/core.js'); nav = core[core.index('const NAV = ['):core.index('/* 搜索：')]
adm = [(full, re.findall(r"\['([a-z]+)', '([^']+)', '[a-z]+', '[a-z]+'\]", l)) for l, full in re.findall(r"\['[a-z]+', '[^']+', \[(.*)\], '([^']+)'\]", nav)]
ok('屏幕和 App 的分组和顺序相同', [t for t, _ in scr] == [t for t, _ in app] and len(scr) == 4, ([t for t, _ in scr], [t for t, _ in app]))
ok('后台也有这些分组，顺序相同', [t for t, _ in adm if t != '网络检测'] == [t for t, _ in scr], [t for t, _ in adm])
for (t, a), (_, b) in zip(scr, app):
    b = [n for _, n, _ in b]; both = [x for x in a if x in b]
    ok(f'{t}：相同的项目顺序相同', both == [x for x in b if x in a] and len(both) >= 2, (a, b))
    if t != '通用': ok(f'{t}：屏幕和 App 完全相同', a == b, (a, b))
for (t, a) in scr:
    m = [n for _, n in dict(adm)[t]]; ok(f'{t}：后台相同的项目顺序相同', [x for x in a if x in m] == [x for x in m if x in a], (a, m))
# 每一页都在、都有入口
pages = set(re.findall(r'^  ([a-z0-9]+)\([a-z]*\) \{', js[js.index('const PAGES = {'):js.index('const TABS')], re.M))
ids = [p for _, l in app for p, _, _ in l] + re.findall(r"\['([a-z0-9]+:?)', '[^']+', '[a-z]+', '", deep)
ok('App：菜单和搜索里的页面都在', all(p.endswith(':') or p in pages for p in ids), [p for p in ids if not p.endswith(':') and p not in pages])
FEAT = {}; exec(re.search(r'FEAT = dict\(.*?\n.*?off\'\)\)', rd('tools/palette.py'), re.S)[0]); FEAT = FEAT or locals()['FEAT']
ics = [i for _, l in app for _, _, i in l] + re.findall(r"\['[a-z0-9]+:?', '[^']+', '([a-z]+)', '", deep)
ok('App：图标都在', all(i in FEAT for i in ics), [i for i in ics if i not in FEAT])
gone = [p for p in pages - {'home', 'net', 'more'} if not re.search(r"go:%s\b|open\('%s'|'%s'" % (p, p, p), re.sub(r'const (NEED|EVERY) = .*', '', js))]
ok('App：每一页都有入口', not gone, gone)
src = ''.join(rd(os.path.relpath(f, R)) for f in glob.glob(R + '/prog/ui/*.html') + glob.glob(R + '/prog/ui/subpages/*.html') + glob.glob(R + '/prog/src/*.c') + glob.glob(R + '/link/src/*.c'))
names = [os.path.basename(f) for f in glob.glob(R + '/prog/ui/subpages/*.html')]; dead = [n for n in names if f'sub:{n}' not in src and f'"{n}"' not in src]
ok('屏幕：每一页都有入口', not dead, dead)
miss = [n for n in set(re.findall(r'act:sub:([a-z0-9]+\.html)', ''.join(rd(os.path.relpath(f, R)) for f in glob.glob(R + '/prog/ui/*.html') + glob.glob(R + '/prog/ui/subpages/*.html')))) if n not in names]
ok('屏幕：入口指向的页面都在', not miss, miss)
print('失败', bad); sys.exit(bool(bad))
