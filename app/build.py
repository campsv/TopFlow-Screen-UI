#!/usr/bin/env python3
"""编译安卓 APP。   build.py 输出.apk 签名文件.jks 密码文件 [中间目录]
需要 Ubuntu 的 aapt、dalvik-exchange、libandroid-23-java、zipalign、apksigner、openjdk，npm 的 esbuild，以及 playwright（画图标）。
ZXING 指向 zxing 源码（Apache-2.0），只编进二维码需要的部分。"""
import glob, json, os, shutil, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE + '/../tools')
import icons, palette
OUT, KEY, PASS = map(os.path.abspath, sys.argv[1:4]); TMP = os.path.abspath(sys.argv[4] if len(sys.argv) > 4 else 'apk-build')
ZXING = os.environ.get('ZXING', '')
if not ZXING: sys.exit('请用 ZXING 环境变量指定 ZXing 源码目录（见 说明.md 的“编译”一节）')
ZXING = os.path.abspath(ZXING) + '/core/src/main/java'; ANDROID = os.environ.get('ANDROID_JAR', '/usr/lib/android-sdk/platforms/android-23/android.jar'); ESBUILD = os.environ.get('ESBUILD', 'esbuild')
import re; VERSION = re.search(r'versionName="([^"]+)"', open(HERE + '/AndroidManifest.xml').read())[1]
def run(*a, **k): subprocess.run(a, check=True, env=dict({x: y for x, y in os.environ.items() if x not in ('JAVA_TOOL_OPTIONS', '_JAVA_OPTIONS')}), **k)
shutil.rmtree(TMP, ignore_errors=True); www = TMP + '/assets/www'; os.makedirs(www); os.makedirs(TMP + '/classes')

# 页面：和屏幕共用配色和图标
theme = [f"html.t{i} {{ " + ' '.join(f'--{k}: {v};' for k, v in t.items() if k not in ('name', 'cls')) + f" --data: {palette.DATA if i != 1 else '#b84c00'}; " + ' '.join(f'--h-{k}: {v};' for k, v in palette.HUE.items()) + ' ' + ' '.join(f'--c{n + 1}: {c};' for n, c in enumerate(palette.CARD_LIGHT if i == 1 else palette.CARD)) + f" color-scheme: {'light' if i == 1 else 'dark'}; }}" for i, t in enumerate(palette.APP)]
open(www + '/theme.css', 'w').write('\n'.join(theme) + '\n')
used = {n: p for n, p in icons.D.items()}
lost = ({x for x in re.findall(r"\b(?:pic|ic)\('([a-z0-9]+)'", open(HERE + '/www/app.js').read())} | {i for i, h in palette.FEAT.values()}) - set(used)
if lost: sys.exit('没有这个图标：' + '、'.join(sorted(lost)))
import base64; LG = HERE + '/../tools/logos/'      # 运营商图标：make_logos.py
logos = {f[:-4]: base64.b64encode(open(LG + f, 'rb').read()).decode() for f in sorted(os.listdir(LG)) if f.endswith('.png')}
opnet = {f'{a} {b}': n for a, b, n in (l.split() for l in open(LG + 'codes.txt') if l[0] != '#')}
opname = {f'{a} {b}': n.strip() for a, b, n in (l.split(' ', 2) for l in open(LG + 'names.txt') if l[0] != '#')}      # 没有图标的写名字：make_names.py
BUILT_FOR = re.search(r'ADMIN_VERSION "([^"]+)"', open(HERE + '/../link/src/admin.h').read())[1]      # 和这个 App 一起发布的设备版本
open(TMP + '/data.js', 'w').write('const BUILT_FOR=' + json.dumps(BUILT_FOR) + ',LOGOS=' + json.dumps(logos) + ',OPNET=' + json.dumps(opnet) + ',OPNAME=' + json.dumps(opname) + ',ICONS=' + json.dumps(used, ensure_ascii=False) + ',FEAT=' + json.dumps(palette.FEAT) + ',THEMES=' + json.dumps([{k: t[k] for k in ('name', 'page', 'card', 'card2', 'acc')} for t in palette.APP], ensure_ascii=False) + ';\n')
for src, name in ((TMP + '/data.js', 'data.js'), (HERE + '/www/app.js', 'app.js')): run(ESBUILD, src, '--target=chrome70', '--charset=utf8', '--legal-comments=inline', '--outfile=' + www + '/' + name, '--log-level=warning')
for f in ('index.html', 'app.css'): shutil.copy(HERE + '/www/' + f, www)
if '--www' in sys.argv: sys.exit()

# 图标：首页的信号格
res = TMP + '/res'; shutil.copytree(HERE + '/res', res)
from playwright.sync_api import sync_playwright
bars = lambda k, dx, dy: ''.join(f'<rect x="{dx + i * 11 * k}" y="{dy + (32 - 8 - i * 6) * k}" width="{7 * k}" height="{(8 + i * 6) * k}" rx="{3.5 * k}"/>' for i in range(5))
def svg(size, fg=True, bg=True, round_=False):      # 108 格的画布，自适应图标只保证中间 66 格看得见
    v = '0 0 108 108' if not round_ else '18 18 72 72'
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="{v}"><defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#63e8b4"/><stop offset="1" stop-color="#2bc9c6"/></linearGradient></defs>' + (f'<rect x="{0 if not round_ else 18}" y="{0 if not round_ else 18}" width="{108 if not round_ else 72}" height="{108 if not round_ else 72}" rx="{0 if not round_ else 17}" fill="url(#g)"/>' if bg else '') + (f'<g fill="#04241f">{bars(.98, 29, 38.5)}</g>' if fg else '') + '</svg>'
with sync_playwright() as p:
    b = p.chromium.launch()
    def png(path, size, **k):
        os.makedirs(os.path.dirname(path), exist_ok=True); pg = b.new_page(viewport={'width': size, 'height': size}); pg.set_content('<style>body{margin:0}svg{display:block}</style>' + svg(size, **k)); pg.screenshot(path=path, omit_background=True); pg.close()
    for d, z in (('mdpi', 1), ('hdpi', 1.5), ('xhdpi', 2), ('xxhdpi', 3), ('xxxhdpi', 4)):
        png(f'{res}/mipmap-{d}/icon.png', int(48 * z), round_=True); png(f'{res}/mipmap-{d}/icon_fg.png', int(108 * z), bg=False); png(f'{res}/mipmap-{d}/icon_bg.png', int(108 * z), fg=False)
    png(TMP + '/icon-512.png', 512, round_=True); b.close()
os.makedirs(res + '/mipmap-anydpi-v26'); open(res + '/mipmap-anydpi-v26/icon.xml', 'w').write('<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android"><background android:drawable="@mipmap/icon_bg"/><foreground android:drawable="@mipmap/icon_fg"/></adaptive-icon>\n')

# 代码
gen = TMP + '/gen/me/topflow/manager'; os.makedirs(gen); open(gen + '/BuildInfo.java', 'w').write(f'package me.topflow.manager;\nfinal class BuildInfo {{ static final String VERSION = "{VERSION}"; private BuildInfo() {{ }} }}\n')
zx = [f for d in ('', '/common', '/common/detector', '/common/reedsolomon', '/qrcode', '/qrcode/decoder', '/qrcode/detector', '/qrcode/encoder') for f in glob.glob(f'{ZXING}/com/google/zxing{d}/*.java') if os.path.basename(f) not in ('MultiFormatReader.java', 'MultiFormatWriter.java', 'package-info.java')]
run('aapt', 'package', '-f', '-m', '-J', TMP + '/gen', '-M', HERE + '/AndroidManifest.xml', '-S', res, '-I', ANDROID)    # R.java: the widget's views
srcs = zx + glob.glob(HERE + '/src/me/topflow/manager/*.java') + glob.glob(gen + '/*.java')
run('javac', '-nowarn', '-Xlint:-options', '-source', '8', '-target', '8', '-g:source,lines', '-encoding', 'UTF-8', '-bootclasspath', ANDROID, '-d', TMP + '/classes', *srcs)
run('dalvik-exchange', '--dex', '--min-sdk-version=24', '--output=' + TMP + '/classes.dex', TMP + '/classes')
apk = TMP + '/a.apk'
run('aapt', 'package', '-f', '-M', HERE + '/AndroidManifest.xml', '-S', res, '-A', TMP + '/assets', '-I', ANDROID, '-F', apk, '--min-sdk-version', '24', '--target-sdk-version', '34')
run('aapt', 'add', '-k', apk, TMP + '/classes.dex', stdout=subprocess.DEVNULL)
run('zipalign', '-f', '4', apk, TMP + '/b.apk')
run('apksigner', 'sign', '--ks', KEY, '--ks-pass', 'file:' + PASS, '--min-sdk-version', '24', '--v1-signing-enabled', 'false', '--v2-signing-enabled', 'true', '--v3-signing-enabled', 'true', '--out', OUT, TMP + '/b.apk')
if os.path.exists(OUT + '.idsig'): os.remove(OUT + '.idsig')
run('apksigner', 'verify', '--min-sdk-version', '24', '--print-certs', OUT)
print(OUT, os.path.getsize(OUT) // 1024, 'KB', '版本', VERSION)
