#!/usr/bin/env python3
"""顶替 curl 送提醒：记下送到哪、送了什么；FAKE_PUSH.code 里是要回的状态，6 这类小的当成 curl 自己出错。"""
import json, os, re, sys
a = sys.argv[1:]; cfg = sys.stdin.read(); body = open('/proc/self/fd/3', 'rb').read(); f = os.environ['FAKE_PUSH']
assert a[a.index('--proto') + 1] == '=https' and '-k' not in a
open(f, 'a').write(json.dumps([re.search(r'^url = "([^"]+)"$', cfg, re.M)[1], json.loads(body)]) + '\n')
c = int(open(f + '.code').read()) if os.path.exists(f + '.code') else 200
if c < 100: sys.exit(c)
print('{}\n%d' % c, end='')
