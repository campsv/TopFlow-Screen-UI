#!/usr/bin/env python3
"""The modules as adb shows them: is the program that looks after messages running? For test_sms.py; asks sim_card.py."""
import json, os, sys, urllib.parse, urllib.request
base = f'http://127.0.0.1:{os.environ["LINK_DATAD"]}/dev/'; get = lambda o: json.load(urllib.request.build_opener(urllib.request.ProxyHandler({})).open(base + urllib.parse.quote(json.dumps(o)), timeout=5))
assert sys.argv[1] == '-s' and sys.argv[3] == 'shell' and 'zte_topsw_wms' in sys.argv[4] and len(sys.argv) == 5
n = {'V3E2T12345': '1', 'V3E1T12345': '2'}[sys.argv[2]]; m = get({})['mods']; svc = m[n].get('svc', 'up')
if os.environ.get('ADB_COUNT'): m[n]['looks'] = m[n].get('looks', 0) + 1
if svc == 'idle': m[n]['svc'] = 'up'; print('\r\nnew\r')
if svc != 'gone': print(' 1300 admin      0:00 zte_topsw_wms\r')
if svc == 'idle' or os.environ.get('ADB_COUNT'): get({'mods': m})
print('\r\nend\r')
