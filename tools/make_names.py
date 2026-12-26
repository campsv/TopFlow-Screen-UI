#!/usr/bin/env python3
"""没有图标的运营商写什么名字：tools/logos/names.txt，“MCC MNC 名字”。
用法: npm pack mcc-mnc-list 解开后  make_names.py package/mcc-mnc-list.json   （平时不用重做；换了 codes.txt 再做一次）
数据来自 npm 的 mcc-mnc-list（MIT），整理自维基百科的移动网络代码表。"""
import json, os, re, sys, unicodedata
HERE = os.path.dirname(os.path.abspath(__file__)); LG = HERE + '/logos/'
have = {tuple(map(int, l.split()[:2])) for l in open(LG + 'codes.txt') if l[0] != '#'}
TAIL = re.compile(r'[\s,]+(co\.?,? ?ltd|company|limited|ltd|inc|llc|l\.l\.c|corp|corporation|gmbh|ag|sa|s\.a|srl|s\.r\.l|sprl|b\.?v|n\.?v|plc|ab|as|a/s|oy|oü|ooo|kk|g\.k|k\.k|jsc|pte|pvt|telecommunications)\.?$', re.I)
def short(s, most=24):
    s = unicodedata.normalize('NFKD', re.sub(r'\([^)]*\)|\[[^]]*\]', '', s)).encode('ascii', 'ignore').decode(); s = ' '.join(s.split()).strip(' ,;-')
    while TAIL.search(s): s = TAIL.sub('', s).strip(' ,')
    if len(s) > most: s = s[:most + 1].rsplit(' ', 1)[0][:most].strip(' ,&-')
    return s
out = {}
for x in json.load(open(sys.argv[1], encoding='utf8')):
    if not re.fullmatch(r'\d{3}', x['mcc'] or '') or not re.fullmatch(r'\d{2,3}', x['mnc'] or '') or x['mcc'] in ('001', '999'): continue
    k = int(x['mcc']), int(x['mnc']); n = short(x['brand'] or x['operator'] or '')
    if k in have or x['status'] in ('Not operational', 'Reserved', 'Returned spare', 'Test Network') or not re.search('[A-Za-z0-9]{2}', n) or n == 'Unassigned': continue
    out.setdefault(k, n)
open(LG + 'names.txt', 'w').write('# MCC MNC name, of the networks without an icon in codes.txt. From mcc-mnc-list (npm, MIT). See LICENSES.txt\n' + ''.join(f'{a} {b} {n}\n' for (a, b), n in sorted(out.items())))
print(len(out))
