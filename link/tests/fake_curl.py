#!/usr/bin/env python3
"""Stands in for curl: checks how it is called and passes the request to sim_card.py."""
import json, os, re, sys, urllib.parse, urllib.request
a = sys.argv[1:]; cfg = sys.stdin.read(); body = open('/proc/self/fd/3', 'rb').read()
assert a[:2] == ['-q', '-sS'] and a[a.index('--proto') + 1] == '=https' and os.path.exists(a[a.index('--cacert') + 1]) and '-k' not in a, a
assert 'BEGIN CERTIFICATE' in open(a[a.index('--cacert') + 1]).read()
url = re.search(r'^url = "(https://[^"]+)"$', cfg, re.M)[1]; assert 'X-Admin-Protocol: gsma/rsp/v2.2.2' in cfg
json.loads(body)
r = json.load(urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{os.environ['LINK_DATAD']}/server?" + urllib.parse.quote(url, safe=''), body)))
if r['code'] < 100: sys.exit(r['code'])
sys.stdout.write(('' if r['body'] is None else json.dumps(r['body'])) + '\n%d' % r['code'])
