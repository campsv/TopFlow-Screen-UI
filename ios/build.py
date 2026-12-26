#!/usr/bin/env python3
"""在 Linux 上编译 iPhone 版。   build.py 输出.ipa [中间目录] [--www]
需要 clang、ld64.lld（LLVM 18）、npm 的 esbuild、playwright（画图标）。没有用苹果的 SDK：系统的类和函数按公开文档写在 src/shim.h，
链接时只写明要用哪些系统库，名字由系统在打开 APP 时去找。在 Mac 上有 Xcode 的话，src/ 里的代码也能直接编译。
出来的 ipa 没有开发者签名，要用自己的 Apple ID 签名后才能装。"""
import os, plistlib, re, shutil, subprocess, sys, zipfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
a = [x for x in sys.argv[1:] if not x.startswith('--')]
OUT = os.path.abspath(a[0]); TMP = os.path.abspath(a[1] if len(a) > 1 else 'ipa-build')
VERSION = re.search(r'versionName="([^"]+)"', open(ROOT + '/app/AndroidManifest.xml').read())[1]
CLANG = os.environ.get('CLANG', 'clang-18'); LLD = os.environ.get('LLD', 'ld64.lld-18'); ESBUILD = os.environ.get('ESBUILD', 'esbuild')
def run(*c, **k): return subprocess.run(c, check=True, **k)
shutil.rmtree(TMP, ignore_errors=True); app = TMP + '/Payload/TopFlow.app'; os.makedirs(app)

# 页面：和安卓版同一份，合成一个文件
run(sys.executable, ROOT + '/app/build.py', TMP + '/x', TMP + '/x', TMP + '/x', TMP + '/www', '--www', stdout=subprocess.DEVNULL); www = TMP + '/www/assets/www/'
read = lambda n: open(www + n, encoding='utf-8').read()
js = run(ESBUILD, '--target=safari14', '--charset=utf8', '--log-level=warning', input=(read('data.js') + read('app.js')).encode(), stdout=subprocess.PIPE).stdout.decode()
html = read('index.html')
def put(old, new):
    global html
    assert html.count(old) == 1, old; html = html.replace(old, new)
put("script-src 'self'; style-src 'self' 'unsafe-inline'", "script-src 'unsafe-inline'; style-src 'unsafe-inline'"); put('user-scalable=no"', 'user-scalable=no, viewport-fit=cover"')
put('<link rel="stylesheet" href="theme.css">\n<link rel="stylesheet" href="app.css">', '<style>\n' + (read('theme.css') + read('app.css')).replace('</', '<\\/') + '</style>')
put('<script src="data.js"></script>\n<script src="app.js"></script>', '<script>\n' + re.sub(r'<(/script|!--)', r'\\x3c\1', js, flags=re.I) + '</script>')
open(app + '/index.html', 'w', encoding='utf-8').write(html)
if '--www' in sys.argv: sys.exit()

# 图标：和安卓版一样的信号格。iPhone 自己切圆角，图里不能有透明
from PIL import Image
from playwright.sync_api import sync_playwright
k, dx, dy = .98, 29, 38.5
bars = ''.join(f'<rect x="{dx + i * 11 * k}" y="{dy + (32 - 8 - i * 6) * k}" width="{7 * k}" height="{(8 + i * 6) * k}" rx="{3.5 * k}"/>' for i in range(5))
svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="SZ" height="SZ" viewBox="0 0 108 108"><defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#63e8b4"/><stop offset="1" stop-color="#2bc9c6"/></linearGradient></defs><rect width="108" height="108" fill="url(#g)"/><g fill="#04241f" transform="translate(54 54) scale(1.35) translate(-54 -54)">{bars}</g></svg>'
with sync_playwright() as p:
    b = p.chromium.launch()
    for name, size in (('AppIcon60x60@2x', 120), ('AppIcon60x60@3x', 180), ('AppIcon1024', 1024)):
        g = b.new_page(viewport={'width': size, 'height': size}); g.set_content('<style>body{margin:0}svg{display:block}</style>' + svg.replace('SZ', str(size))); f = f'{TMP}/{name}.png'; g.screenshot(path=f); g.close()
        Image.open(f).convert('RGB').save((app if size < 1000 else TMP) + f'/{name}.png')
    b.close()

# 代码
target = ['-target', 'arm64-apple-ios14.0', '-nostdlibinc', '-I' + HERE + '/include', '-I' + ROOT + '/prog/include', '-Os', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-property-attribute-mismatch']
run(CLANG, *target, '-fobjc-arc', '-fblocks', '-Wno-nullability-completeness', '-c', HERE + '/src/main.m', '-o', TMP + '/main.o')
run(CLANG, *target, '-c', ROOT + '/prog/src/qr.c', '-o', TMP + '/qr.o')
# 系统库只写路径，不写里面有什么；-undefined dynamic_lookup 让系统自己去找
libs = ['/usr/lib/libSystem.B.dylib', '/usr/lib/libobjc.A.dylib'] + [f'/System/Library/Frameworks/{n}.framework/{n}' for n in ('Foundation', 'CoreFoundation', 'UIKit', 'WebKit', 'AVFoundation', 'CoreImage', 'QuartzCore', 'CoreGraphics', 'Security')]
tbds = []
for l in libs:
    f = f"{TMP}/{os.path.basename(l)}.tbd"; tbds.append(f)
    syms = "exports:\n  - targets: [ arm64-ios ]\n    symbols: [ dyld_stub_binder ]\n" if 'libSystem' in l else ''
    open(f, 'w').write(f"--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-ios ]\ninstall-name: '{l}'\ncurrent-version: 1\ncompatibility-version: 1\n{syms}...\n")
run(LLD, '-arch', 'arm64', '-platform_version', 'ios', '14.0', '17.0', '-undefined', 'dynamic_lookup', '-no_fixup_chains', '-adhoc_codesign', '-dead_strip', '-e', '_main', '-o', app + '/TopFlow', TMP + '/main.o', TMP + '/qr.o', *tbds)
os.chmod(app + '/TopFlow', 0o755)

plistlib.dump({
    'CFBundleIdentifier': 'me.topflow.manager', 'CFBundleName': 'TopFlow', 'CFBundleDisplayName': 'TopFlow 管家', 'CFBundleExecutable': 'TopFlow', 'CFBundlePackageType': 'APPL', 'CFBundleInfoDictionaryVersion': '6.0',
    'CFBundleShortVersionString': VERSION, 'CFBundleVersion': VERSION, 'CFBundleDevelopmentRegion': 'zh-Hans', 'CFBundleSupportedPlatforms': ['iPhoneOS'], 'LSRequiresIPhoneOS': True, 'MinimumOSVersion': '14.0', 'UIDeviceFamily': [1],
    'DTPlatformName': 'iphoneos', 'DTPlatformVersion': '17.0', 'DTSDKName': 'iphoneos17.0', 'UIRequiredDeviceCapabilities': ['arm64'],
    'CFBundleIcons': {'CFBundlePrimaryIcon': {'CFBundleIconFiles': ['AppIcon60x60'], 'UIPrerenderedIcon': False}},
    'UILaunchScreen': {}, 'UISupportedInterfaceOrientations': ['UIInterfaceOrientationPortrait'], 'UIViewControllerBasedStatusBarAppearance': True, 'ITSAppUsesNonExemptEncryption': False,
    'NSAppTransportSecurity': {'NSAllowsArbitraryLoads': True},       # 设备的服务只有不加密的 HTTP，代码里只许连局域网和 Tailscale 的地址。不能再写 NSAllowsLocalNetworking：有了它，前一项就不算数，100.x 会连不上
    'NSCameraUsageDescription': '用来扫 eSIM 的二维码', 'NSPhotoLibraryUsageDescription': '用来从相册里选 eSIM 的二维码图片', 'NSLocalNetworkUsageDescription': '用来连接你的 TopFlow 设备',
}, open(app + '/Info.plist', 'wb'))
open(app + '/PkgInfo', 'w').write('APPL????')
shutil.copytree(ROOT + '/ios/licenses', app + '/licenses') if os.path.isdir(ROOT + '/ios/licenses') else None
if os.path.exists(OUT): os.remove(OUT)
with zipfile.ZipFile(OUT, 'w', zipfile.ZIP_DEFLATED) as z:
    for d, _, fs in sorted(os.walk(TMP + '/Payload')):
        for f in sorted(fs): z.write(os.path.join(d, f), os.path.relpath(os.path.join(d, f), TMP))
print(OUT, os.path.getsize(OUT) // 1024, 'KB', '版本', VERSION)
