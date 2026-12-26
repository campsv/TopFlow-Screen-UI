#!/usr/bin/env python3
"""顶替 topflow-remote：照着 ctl 文件里写的报状态，记下收到了什么。"""
import json, os, sys, threading, time
d = sys.argv[1]; os.makedirs(d, exist_ok=True); log = open(os.environ['FAKE_REMOTE'] + '.log', 'a')
def note(*a): log.write(json.dumps(a) + '\n'); log.flush()
note('start', sys.argv[2:], [k for k in os.environ if k.lower().endswith('_proxy') or k.startswith('TS_')]); print('{"state":"starting"}', flush=True)
def orders():
    for l in sys.stdin: note('order', l.strip()); os._exit(0)
    note('end'); os._exit(0)
threading.Thread(target=orders, daemon=True).start(); was = None
while True:
    try: s = open(os.environ['FAKE_REMOTE']).read()
    except OSError: s = ''
    if s == 'die': os._exit(3)
    if s and s != was: was = s; print(s, flush=True)
    time.sleep(.1)
