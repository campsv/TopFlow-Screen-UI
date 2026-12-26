#!/usr/bin/env python3
"""把 palette.py 写成屏幕程序用的 palette.h。用法：make_palette.py 输出.h"""
import sys
from palette import THEMES, SIG, DATA
h = lambda c: '0x' + c[1:].upper() + 'u'
K = ['page', 'card', 'card2', 'txt', 'dim', 'faint', 'line', 'acc', 'ai', 'ok', 'info', 'warn', 'bad']
o = ['/* 由 tools/make_palette.py 生成 */', '#pragma once', 'enum { ' + ', '.join('UI_' + k.upper() for k in K) + ', UI_N };', 'typedef struct { const char *name, *cls; unsigned c[UI_N]; } ui_theme_t;', '__attribute__((unused)) static const ui_theme_t UI_THEMES[] = {']
for t in THEMES: o.append(f'    {{ "{t["name"]}", "{t["cls"]}", {{ ' + ', '.join(h(t[k]) for k in K) + ' } },')
o += ['};', '/* signal: poor, fair, good, excellent; top, bottom, ink */', '__attribute__((unused)) static const unsigned UI_SIG[4][3] = { ' + ', '.join('{ ' + ', '.join(map(h, s)) + ' }' for s in SIG) + ' };', f'#define UI_DATA {h(DATA)}', 'unsigned ui_color(int which);   /* of the theme in use */']
open(sys.argv[1], 'w').write('\n'.join(o) + '\n')
