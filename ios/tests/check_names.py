#!/usr/bin/env python3
"""Compares every class, method, property and constant in src/shim.h with the .NET bindings for iOS
(github.com/dotnet/macios, MIT), which list the real names.   check_names.py MACIOS/src"""
import re, sys, glob
S = sys.argv[1]; txt = {f: open(f, encoding='utf-8-sig').read() for f in glob.glob(S + '/*.cs') + glob.glob(S + '/*/*.cs')}; ALL = '\n'.join(txt.values())
shim = open(__file__.rsplit('/', 2)[0] + '/src/shim.h').read(); shim = re.sub(r'/\*.*?\*/', '', shim, flags=re.S)
ALIAS = {'NSURL': 'NSUrl', 'NSMutableURLRequest': 'NSMutableUrlRequest', 'NSURLRequest': 'NSUrlRequest', 'NSURLResponse': 'NSUrlResponse', 'NSHTTPURLResponse': 'NSHttpUrlResponse', 'NSURLSession': 'NSUrlSession', 'NSURLSessionConfiguration': 'NSUrlSessionConfiguration', 'NSURLSessionTask': 'NSUrlSessionTask', 'NSURLSessionDataTask': 'NSUrlSessionDataTask', 'NSURLSessionTaskDelegate': 'NSUrlSessionTaskDelegate', 'NSURLAuthenticationChallenge': 'NSUrlAuthenticationChallenge', 'NSURLCredential': 'NSUrlCredential', 'NSJSONSerialization': 'NSJsonSerialization', 'CIQRCodeFeature': 'CIQRCodeFeature'}
# written by hand in the bindings, or plain language runtime: known from the language itself
PLAIN = {'new', 'alloc', 'init', 'class', 'copyWithZone:', 'objectAtIndexedSubscript:', 'objectForKeyedSubscript:', 'setObject:forKeyedSubscript:', 'countByEnumeratingWithState:objects:count:', 'isKindOfClass:', 'respondsToSelector:', 'UTF8String', 'length', 'stringWithFormat:', 'stringWithUTF8String:', 'arrayWithObjects:count:', 'dictionaryWithObjects:forKeys:count:', 'numberWithInt:', 'numberWithBool:', 'numberWithInteger:', 'numberWithLong:', 'count', 'bezierPath', 'performSelectorOnMainThread:withObject:waitUntilDone:', 'performSelectorInBackground:withObject:'}
def block(c):
    out = []
    for m in re.finditer(r'(?:partial )?(?:interface|class) (?:I)?' + re.escape(ALIAS.get(c, c)) + r'\b[^{;]*\{', ALL):
        i = m.end(); d = 1
        while d and i < len(ALL): d += {'{': 1, '}': -1}.get(ALL[i], 0); i += 1
        out.append(ALL[m.start():i])
    return '\n'.join(out)
bad = []; GET = []; n = 0; parents = {}
for m in re.finditer(r'@(interface|protocol) (\w+)(?: : (\w+))?([^\n]*@end|[^\n]*\n.*?@end)', shim, re.S):
    kind, c, base, body = m.groups(); parents[c] = base
    b = block(c); up = base
    if not b and c not in ('NSConstantString', 'NSCopying', 'NSFastEnumeration', 'NSObject', 'NSString'): bad.append(('没有这个类', c)); continue
    sel = []
    for t in re.findall(r'^[-+] \([^;]*;', body, re.M):
        t = re.sub(r'__attribute__.*', ';', t); t = re.sub(r'\((?:[^()]|\([^()]*\)|\((?:[^()]|\([^()]*\))*\))*\)', '', t); parts = re.findall(r'(\w+):', t); sel.append(''.join(p + ':' for p in parts) if parts else re.match(r'[-+]\s*(\w+)', t)[1])
    for a, names in re.findall(r'@property(?: \(([^)]*)\))?\s+([^;]+);', body):
        g = re.search(r'getter=(\w+)', a or ''); ns = re.findall(r'(\w+)\s*(?:,|$)', names)
        for x in ns:
            sel.append(x)
            if g: GET.append((c, x, g[1]))
        if 'readonly' not in (a or ''):
            for x in ns: sel.append('SET ' + x)
    for s in sel:
        setter = s.startswith('SET '); s = s.replace('SET ', ''); n += 1
        if s in PLAIN: continue
        q = re.search(r'Export \("' + re.escape(s) + r'"', b)
        where = b
        if not q:
            q = re.search(r'(?:Export \("|[sS]el(?:ector)?\.?\w*\s*\(?")' + re.escape(s) + r'"', ALL); where = ALL
            if not q: bad.append(('没有这个方法', c, s)); continue
            print('  在别处定义：', c, s)
        if setter:
            tail = where[q.end():q.end() + 700]; end = tail.find('[Export'); tail = tail[:end if end > 0 else None]
            if 'set' not in tail and 'Bind' not in tail: bad.append(('无法写', c, s))
for names in re.findall(r'extern (?:const \w+|NSString \*const) ([^;]+);', shim):
    for x in re.findall(r'\b(\w+)\b', names.replace('const', '')):
        n += 1
        if x in ('kCFBooleanTrue',): continue
        if not re.search(r'"' + x + '"', ALL): bad.append(('没有这个常量', x))
for c, x, g in GET:
    if not re.search(r'Bind \("' + g + '"', block(c)): bad.append(('getter 名不对', c, x, g))
print('核对', n, '个名字，有问题', len(bad)); [print('  ', b) for b in bad]; sys.exit(bool(bad))
