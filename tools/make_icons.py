#!/usr/bin/env python3
"""把 icons.py 里的图标画成屏幕程序用的字形表。用法：make_icons.py 输出.h（需要 playwright 和 chromium）"""
import io, sys
from PIL import Image
from playwright.sync_api import sync_playwright
from icons import NAMES, SIZES, svg
out = ['/* 由 tools/make_icons.py 生成：每个图标在每个字号下的灰度图 */', f'enum {{ ICON_N = {len(NAMES)}, ICON_SZ = {len(SIZES)} }};', 'static const unsigned char ICON_PX[ICON_SZ] = { ' + ', '.join(map(str, SIZES)) + ' };']
with sync_playwright() as p:
    b = p.chromium.launch()
    for z in SIZES:
        w = z + 4; pg = b.new_page(viewport={'width': w * len(NAMES), 'height': w})
        pg.set_content('<style>html,body{margin:0;background:transparent;color:#fff}svg{position:absolute;top:2px}</style>' + ''.join(svg(n, z, f' style="left:{i*w+2}px"') for i, n in enumerate(NAMES)))
        a = Image.open(io.BytesIO(pg.screenshot(omit_background=True))).convert('RGBA').getchannel('A')
        px = b''.join(a.crop((i * w + 2, 2, i * w + 2 + z, 2 + z)).tobytes() for i in range(len(NAMES)))
        out.append(f'static const unsigned char ICON_{z}[ICON_N * {z} * {z}] = {{\n' + '\n'.join(','.join(map(str, px[i:i+40])) + ',' for i in range(0, len(px), 40)) + '\n};'); pg.close()
    b.close()
out.append('static const unsigned char *const ICON_DATA[ICON_SZ] = { ' + ', '.join(f'ICON_{z}' for z in SIZES) + ' };')
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
from icons import CODE
open(sys.argv[1].replace('icons_data.h', '../include/icons.h'), 'w').write('/* 由 tools/make_icons.py 生成：图标当字符用 */\n#pragma once\n' + ''.join(f'#define IC_{n.upper()} "' + ''.join(f'\\x{c:02x}' for c in chr(CODE[n]).encode()) + '"\n' for n in NAMES))
print(len(NAMES), '个图标', sum(len(NAMES) * z * z for z in SIZES) // 1024, 'KB')
