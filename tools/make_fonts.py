#!/usr/bin/env python3
"""裁出屏幕用的字体：英文数字用 Inter，中文用 Noto Sans CJK SC，各有常规、粗体和中间一档（小号粗体用，笔画不会粘在一起）。都是 OFL 1.1，改名后随包带上。
用法：make_fonts.py 输出目录 [Inter 目录] [Noto CJK 目录]"""
import os, sys
from fontTools import subset
from fontTools.ttLib import TTCollection, TTFont
OUT = sys.argv[1]; INTER = sys.argv[2] if len(sys.argv) > 2 else '/usr/share/fonts/opentype/inter'; NOTO = sys.argv[3] if len(sys.argv) > 3 else '/usr/share/fonts/opentype/noto'
os.makedirs(OUT, exist_ok=True)
gb = set()
for h in range(0xA1, 0xF8):
    for l in range(0xA1, 0xFF):
        try: gb.add(ord(bytes((h, l)).decode('gb2312')))
        except UnicodeDecodeError: pass
latin = set(range(0x20, 0x7F)) | set(range(0xA0, 0x180)) | set(map(ord, '–—‘’“”•…‹›€™−×÷≈≤≥←↑→↓°·'))
def cut(font, cps, name, path):
    o = subset.Options(); o.layout_features = []; o.hinting = False; o.desubroutinize = False; o.name_IDs = [1, 2, 3, 4, 6, 13, 14, 0]; o.notdef_outline = True; o.drop_tables += ['vhea', 'vmtx', 'VORG', 'BASE', 'GSUB', 'GPOS', 'GDEF', 'DSIG', 'STAT', 'MVAR']
    s = subset.Subsetter(o); s.populate(unicodes=cps); s.subset(font)
    for r in font['name'].names:
        if r.nameID in (1, 3, 4): r.string = name
        if r.nameID == 6: r.string = name.replace(' ', '')
    if 'CFF ' in font:
        c = font['CFF '].cff; c.fontNames = [name.replace(' ', '')]
        t = c.topDictIndex[0]; t.FullName = name; t.FamilyName = name
    font.save(path); print(path, os.path.getsize(path) // 1024, 'KB', len(font.getGlyphOrder()), '个字形')
for li, w, out in (('Regular', 'Regular', ''), ('Bold', 'Bold', '-bold'), ('SemiBold', 'Medium', '-mid')):
    cut(TTFont(f'{INTER}/Inter-{li}.otf'), latin, f'PlanA Latin {li}', f'{OUT}/latin{out}.otf')
    col = TTCollection(f'{NOTO}/NotoSansCJK-{w}.ttc')
    f = next(f for f in col.fonts if 'CJK SC' in f['name'].getDebugName(1) + (f['name'].getDebugName(16) or '') and 'Mono' not in f['name'].getDebugName(1))
    cut(f, {c for c in gb if c >= 0x2000}, f'PlanA Han {w}', f'{OUT}/han{out}.otf')
