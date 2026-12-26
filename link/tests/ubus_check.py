#!/usr/bin/env python3
"""Every ubus call in our sources against what the real device listed: object, method, names and kinds of the arguments."""
import json, re, sys, pathlib
T = pathlib.Path(__file__).parent; ROOT = T.parent.parent
SIG, svc = {}, None
for l in (T / 'ubus_methods.txt').read_text().splitlines():
    m = re.match(r"'([^']+)' @", l)
    if m: svc = SIG.setdefault(m[1], {}); continue
    m = re.match(r'\s+"(\w+)":\{(.*)\}$', l)
    if m: svc[m[1]] = dict(re.findall(r'"([^"]+)":"([^"]+)"', m[2]))
OBJ = set((T / 'ubus_objects.txt').read_text().split())
bad, outside, n = [], {}, 0
def check(where, s, m, args):
    global n
    n += 1
    if s not in OBJ and s not in SIG: bad.append(f'{where}: the device has no object {s}'); return
    if s not in SIG: outside.setdefault(f'{s} {m}', []).append(where); return
    if m not in SIG[s]: bad.append(f'{where}: {s} has no method {m}'); return
    for k, v in re.findall(r'"(\w+)"\s*:\s*("?)', args):
        if k not in SIG[s][m]:
            if SIG[s][m]: bad.append(f'{where}: {s} {m} has no argument {k}')
        elif (SIG[s][m][k] == 'Integer') == bool(v): bad.append(f'{where}: {s} {m}: {k} must be {SIG[s][m][k]}')
for f in sorted([*ROOT.glob('link/src/*.c'), *ROOT.glob('prog/src/*.c'), *ROOT.glob('prog/scripts/*.sh'), *ROOT.glob('pack/*.sh'), *ROOT.glob('pack/**/*.sh')]):
    t = re.sub(r'#ifdef LINK_TEST\n.*?#(?:endif|else)', lambda m: '\n' * m[0].count('\n'), f.read_text(errors='replace'), flags=re.S); flat = t.replace('\\"', '"')
    at = lambda p, s=t: f'{f.relative_to(ROOT)}:{s[:p].count(chr(10)) + 1}'
    for m in re.finditer(r'\b(?:ubus|call|datad_ubus_call_async)\((?:&\w+, *)?"([\w.]+)", *"(\w+)", *("(?:[^"\\]|\\.)*"|\w+)', t):
        a = m[3].replace('\\"', '"')
        if not a.startswith('"'):           # built just above
            b = [x for x in re.finditer(r'snprintf\(' + re.escape(m[3]) + r',[^;]*;', t[:m.start()])]
            a = b[-1][0].replace('\\"', '"') if b and m.start() - b[-1].start() < 1500 else ''
        check(at(m.start()), m[1], m[2], a)
    for m in re.finditer(r"ubus (?:-\w \d+ |-\w )*call ([\w.]+) (\w+)(?: '(\{.*?\})')?", flat): check(at(m.start(), flat), m[1], m[2], m[3] or '')
print(f'{n} ubus calls looked at, {len(bad)} wrong')
for b in bad: print('  WRONG', b)
if '-v' in sys.argv:
    for k, w in sorted(outside.items()): print('  no signature given:', k, '-', ', '.join(w[:3]))
sys.exit(bool(bad))
