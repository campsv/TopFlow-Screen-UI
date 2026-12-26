#!/usr/bin/env python3
"""A stand-in for the modem's SIM service with an eUICC in the tray, the vendor's SIM status
and an operator's server. For tests on a PC only.   sim_card.py DIR DATAD_PORT"""
import base64, hashlib, http.server, json, os, socket, sys, threading, time, urllib.parse, urllib.request
DIR, PORT = sys.argv[1], int(sys.argv[2])
def L(n): return bytes([n]) if n < 128 else bytes([0x81, n]) if n < 256 else bytes([0x82, n >> 8, n & 255]) if n < 65536 else bytes([0x83, n >> 16, n >> 8 & 255, n & 255])
def T(tag, *v): b = b''.join(v); return bytes.fromhex(tag) + L(len(b)) + b
def rd(b, i=0):
    t = [b[i]]; i += 1
    if t[0] & 0x1F == 0x1F:
        while True: t.append(b[i]); i += 1; 
        # (never reached: long tags of two bytes end at once)
    return t, i
def parse(b):
    out, i = [], 0
    while i < len(b):
        s = i; n = 1
        if b[i] & 0x1F == 0x1F:
            while b[i + n] & 0x80: n += 1
            n += 1
        tag = b[i:i + n].hex().upper(); i += n
        l = b[i]; i += 1
        if l & 0x80: k = l & 0x7F; l = int.from_bytes(b[i:i + k], 'big'); i += k
        out.append((tag, b[i:i + l], b[s:i + l])); i += l
    return out
def get(b, *path):
    for p in path:
        b = next((v for t, v, _ in parse(b) if t == p), None)
        if b is None: return None
    return b
def bcd(s): s += 'F' * (len(s) % 2); return bytes(int(s[i + 1] + s[i], 16) for i in range(0, len(s), 2))
def unbcd(b): return ''.join(f'{x & 15:X}{x >> 4:X}' for x in b).rstrip('F')

C = {"eid": "89049032000001000000012345678901", "kind": "euicc", "src": "0", "free": 412000, "busy": 0, "follow": True, "stale": 0, "noack": False, "channels": 0, "log": [], "mode": 0, "power": [],
     "profiles": [["8986011234567890123", "联通流量卡", "China Unicom", "", 1], ["8985200000000000456", "Travel Asia 10GB", "Airalo", "旅行用", 0], ["8901260000000000789", "T-Mobile", "T-Mobile US", "", 0]],
     "receipts": [], "seq": 10, "modem": "8986011234567890123", "session": None, "sent": [], "lost": 0, "sm": {}}
def l3(n):      # SIM_ALL_L3: 1, every card that is up gets lo; or three names, one for each card
    v = os.environ.get("SIM_ALL_L3", ""); k = {"zte_mwan2": 0, "zte_mwan3": 1, "zte_mwan4": 2}.get(n, -1)
    if "," in v and k >= 0 and D["links"].get(n): return {"l3_device": v.split(",")[k]}
    return {"l3_device": "lo"} if n == "zte_mwan2" or (v and D["links"].get(n)) else {}
D = {"mode": "MULTIWAN", "links": {"zte_mwan2": True, "zte_mwan3": True, "zte_mwan4": True}, "net": True, "need": {}, "stuck_routes": 0, "select": "WL_AND_5G", "roam": "Home", "nsm": "auto_select", "scan": [], "reg": "manual_success", "month": [6 << 30, 1 << 30], "limit": {}, "calib": True, "calls": [], "noset": False, "stubborn": [], "wrong": [], "thermal": 0, "guest": True, "clearday": 1,
     "modems": [{"iccid": "8986011234567890123", "op": "China Unicom", "rx": 1000, "tx": 500, "secs": 100, "pci": 88, "cid": 700, "rsrp": -80, "nr": True, "band": "NR5G BAND 78", "up": True},
                {"iccid": "8986021234567890124", "op": "CMCC", "rx": 2000, "tx": 0, "secs": 100, "pci": 12, "cid": 801, "rsrp": -95, "nr": False, "band": "LTE BAND 3", "up": True},
                {"iccid": "8986031234567890125", "op": "CTCC", "rx": 3000, "tx": 0, "secs": 100, "pci": 13, "cid": 802, "rsrp": -99, "nr": False, "band": "LTE BAND 1", "up": True}]}
def datad(path, body=None):             # the pages' stand-in for datad (sim_datad.py) is two ports below: one fan for both
    try: return json.loads(urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{PORT - 2}{path}', body), timeout=3).read())
    except (OSError, ValueError): return {}
def state():
    return {**({"cooling": c} if (c := datad('/state').get('cooling')) else {}), "modems": [{"subid": str(i + 1), "sim": {"iccid": m["iccid"], "state": "modem_init_complete"}, "wwan": {"status": "ipv4_connected" if m["up"] else "ipv4_disconnected"},
        "traffic": {"rx_bytes": m["rx"], "tx_bytes": m["tx"], "session_time": m["secs"], "rx_speed": 1000000, "tx_speed": 5},
        "net": {"operator": m["op"], "type": "SA" if m["nr"] else "LTE", "band": m["band"], "cell_id": m["cid"], **({"nr_pci": m["pci"], "nr_rsrp": m["rsrp"], "nr_channel": 627264, "nr_snr": "11.0"} if m["nr"] else {"lte_pci": m["pci"], "lte_rsrp": m["rsrp"]})}} for i, m in enumerate(D["modems"])],
        "net": tune_net(), "traffic": {"rx_speed": 3000000, "tx_speed": 15}, "battery": {"percent": 77, "charger_connect": 1}, "thermal": {"cpu_celsius": 50, "protection": {"level": D["thermal"]}},
        "clients": {"total": 2, "list": D.get("clients", [{"mac": "32:03:f1:e9:5c:ab", "name": "Secret", "ip": "192.168.0.101"}])}, "system": {"uptime": 999}, "sms": {"list": [{"text": "SECRET"}] + D["sms1"]}}
# bands: what each one gives here (rsrp, sinr); "bands" the lock the vendor has now
D["tune"] = {"sig": {"78": [-92, 11.0], "41": [-97, 4.0], "28": [-78, 13.0], "1": [-88, 9.0]}, "all": "1,3,28,41,78,79", "bands": "1,3,28,41,78,79", "sets": [], "refuse": False}
def tune_net():
    t = D["tune"]; on = [int(b) for b in t["bands"].split(",") if b]; here = [b for b in on if str(b) in t["sig"]]
    if not here: return {"type": "NO_SERVICE", "nr_band": "", "nr_rsrp": 0, "nr_snr": "0", "sa_bands": t["bands"], "nr_sa_supported_bands": t["all"]}
    b = 78 if 78 in here else here[0]; r, q = t["sig"][str(b)]
    return {"type": "LIMITED_SERVICE" if D.get("limited") or D.get("stuck") else "SA", "nr_band": f"n{b}", "nr_rsrp": r, "nr_snr": f"{q:.1f}", "sa_bands": t["bands"], "nr_sa_supported_bands": t["all"]}
def online():
    up = [k for k, v in D["links"].items() if v and k in D["links"]]
    if not D["net"] or D["stuck_routes"]: return False
    if D["need"].get("bonded_with") and D["mode"] == "SMULTIWAN" and not any(l in up for l in D["need"]["bonded_with"]): return False
    return any(l not in D["need"].get("dead", []) for l in up)
import re
SIG, _s = {}, None
for _l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ubus_methods.txt')):
    _m = re.match(r"'([^']+)' @", _l)
    if _m: _s = SIG.setdefault(_m[1], {}); continue
    _m = re.match(r'\s+"(\w+)":\{(.*)\}$', _l.rstrip())
    if _m: _s[_m[1]] = dict(re.findall(r'"([^"]+)":"([^"]+)"', _m[2]))
KIND = {"String": str, "Integer": int}
def strict(svc, m, a):                  # the real device's own list of methods and arguments
    if svc not in SIG: return
    if m not in SIG[svc]: D["wrong"].append(f"{svc} {m}"); return
    for k, v in a.items():
        if k not in SIG[svc][m] or not isinstance(v, KIND.get(SIG[svc][m][k], object)): D["wrong"].append(f"{svc} {m} {k}={v!r}")
def vendor(svc, m, a):
    D["calls"].append([svc, m, a]); r = {}; strict(svc, m, a)
    if svc == 'test' and m == 'nw': return {"nw": not D.get("nwgone")}
    if svc == 'test' and m == 'nwstart':
        D["nwstarts"] = D.get("nwstarts", 0) + 1
        if D["nwstarts"] >= D.get("nwheals", 1): D["nwgone"] = False
        return {}
    if svc == 'test': return {"online": online()}

    if svc == 'uci': return {"value": D.get("msim", "1") if a.get("option") == 'msim_feature_enable' else D["mode"]}
    if svc.startswith('network.interface.'):
        n = svc[18:]
        if m == 'status': return {"up": D["links"].get(n, False) and not (n == 'zte_mwan2' and (D.get('limited') or D.get('stuck')) and not D.get('online1')), "pending": False, **l3(n)}
        if n in D["links"] and not (m == 'down' and n in D["stubborn"]) and not (m == 'up' and n == 'zte_mwan2' and (C["mode"] == 1 or D.get("detached"))) and not (m == 'up' and any(n == LINK4[w] and not ready4(w) for w in "12")): D["links"][n] = m == 'up'
        return {}
    if svc == 'zwrt_router.api':
        if m == 'router_set_wan_mode':
            if D["mode"] != a["opms_wan_mode"] and a["opms_wan_mode"] == 'MULTIWAN' and D.get("breaks"): D["stuck_routes"] = 1
            D["mode"] = a["opms_wan_mode"]
        return {}
    if svc == 'zte_nwinfo_api':
        if m == 'nwinfo_get_netinfo': return {"net_select": D["select"], "simcard_roam": "" if C["mode"] == 1 or D.get("detached") else D["roam"], "net_select_mode": D["nsm"], "network_type": "NO_SERVICE" if C["mode"] == 1 or D.get("detached") else "LIMITED_SERVICE" if D.get("stuck") else "SA"}
        if m == 'nwinfo_set_netselect':
            if "net_select" in a: D["select"] = a["net_select"]
            if D.get("detached") != 'hard': D["detached"] = False
        if m == 'nwinfo_manual_scan':
            D["scan"] = ["manual_selecting"] * 3 + [D.get("scan_end", "manual_selected")]
            if D.get("scan_drop"): D["detached"] = D["scan_drop"]; D["links"]["zte_mwan2"] = False   # the modem leaves the network to search
        if m == 'nwinfo_m_netselect_status' and D.get('slow'): time.sleep(D['slow']); return {"m_netselect_status": "manual_selecting"}
        if m == 'nwinfo_m_netselect_status': return {"m_netselect_status": D["scan"].pop(0) if len(D["scan"]) > 1 else (D["scan"] or [""])[0]}
        if m == 'nwinfo_m_netselect_contents': return {"m_netselect_contents": D.get("found", '2,China Unicom,46001,12;1,"CHN-CT",46011,7;3,中国移动,46000,7;x,bad,,;')}
        if m == 'nwinfo_manual_register':
            D["nreg"] = D.get("nreg", 0) + 1
            first = D.get("reg_first") and D["nreg"] == 1
            D["regs"] = list(D["reg_seq"]) if D.get("reg_seq") else ["", "manual_selecting", "manual_fail" if first else D["reg"]]
            if D["reg"] == 'manual_success' and not first: D["nsm"] = 'manual_select'; D["detached"] = False if D.get("detached") != 'hard' else 'hard'
        if m == 'nwinfo_m_netselect_result': return {"m_netselect_result": D["regs"].pop(0) if len(D.get("regs", [])) > 1 else (D.get("regs") or [""])[0]}
        return {}
    if svc == 'zwrt_apn_object':
        v = D["vapn"].get(str(a["slotId"]))
        if not v: return {}
        return {"get_apn_mode": {"apn_mode": v["mode"]}, "getAutoApnList": {"apnListArray": []}, "getManuApnList": {"apnListArray": v["list"]}, "get_enabled_manu_apn_id": {"profileId": v["on"]}}[m]
    if svc == 'zwrt_data':
        if a.get("subid") != int(C["src"] or 0) + 1: return {}
        if m == 'set_wwandst_monthlimit' and not D["noset"]: D["limit"] = a
        if m == 'get_wwandst_monthlimit': return D["limit"]
        if m == 'get_wwandst_clearday': return {"clearday": D["clearday"]}
        if m == 'set_wwandst_calibmonth' and D["calib"]: D["month"] = [int(a["value"]), 0]
        if m == 'get_wwandst': return {"month_rx_bytes": D["month"][0], "month_tx_bytes": str(D["month"][1])}
    return r
M = threading.RLock()
def enabled(): return next((p for p in C["profiles"] if p[4]), None)
def receipt(op, iccid, install=None):
    C["seq"] += 1
    C["receipts"].append((C["seq"], op, "sm.example.com", iccid, install))
def meta(r): return T('BF2F', T('80', bytes([r[0]])), T('81', b'\x04', bytes([r[1]])), T('0C', r[2].encode()), T('5A', bcd(r[3])))
def pending(r):
    if r[1] == 0x80: return T('BF37', T('BF27', T('80', b'\1\2\3\4'), meta(r), T('06', b'\x2b'), T('A2', T('A0', T('4F', b'\xA0')) if not r[4] else T('A1', T('80', b'\5'), T('81', bytes([r[4]]))))), T('5F37', b'\0' * 64))
    return T('30', meta(r), T('5F37', b'\0' * 64), T('30', b'\1'), T('30', b'\2'))
def command(b):
    tag, v, _ = parse(b)[0]
    C["log"].append(tag)
    if C["noack"] and tag == C["noack"]: return None
    if tag == 'BF3E': return T('BF3E', T('5A', bytes.fromhex(C["eid"])))
    if tag == 'BF22': return T('BF22', T('81', b'\2\3\1'), T('82', b'\2\2\2'), T('83', b'\4\2\0'), T('84', T('81', b'\0'), T('82', C["free"].to_bytes(4, 'big')), T('83', b'\x10\0')), T('85', b'\4\x7F'), T('88', b'\2\x90'), T('A9', T('04', bytes.fromhex('81370f5125d0b1d408d4c3b232e6d25e795bebfb'))), T('AA', T('04', bytes.fromhex('81370f5125d0b1d408d4c3b232e6d25e795bebfb'))), T('04', b'\0\0\1'), T('0C', b'GI-XX'))
    if tag == 'BF20': return T('BF20', T('82', b'\2\2\2'), T('A9', T('04', b'\1' * 20)), T('AA', T('04', b'\1' * 20)))
    if tag == 'BF2D': return T('BF2D', T('A0', *[T('E3', T('5A', bcd(i)), T('4F', bytes.fromhex('A0000005591010FFFFFFFF8900001%03d' % (k * 100 + 100))), T('9F70', bytes([e])), *([T('90', nick.encode())] if nick else []), T('91', pr.encode()), T('92', n.encode()), *([] if get(v, '5C') else [T('94', b'\x89' * 900)]), T('95', b'\2')) for k, (i, n, pr, nick, e) in enumerate(C["profiles"])]))
    if tag in ('BF31', 'BF32'):
        i = unbcd(get(v, 'A0', '5A')); p = next((x for x in C["profiles"] if x[0] == i), None)
        if C["busy"]: C["busy"] -= 1; return T(tag, T('80', b'\5'))
        if not p: return T(tag, T('80', b'\1'))
        if p[4]: return T(tag, T('80', b'\2'))
        old = enabled()
        if old: old[4] = 0; receipt(0x20, old[0])
        p[4] = 1; receipt(0x40, i)
        if C["follow"]: C["modem"] = i; C["stale"] = 2
        if C["lost"]: C["lost"] = 0; return None
        return T(tag, T('80', b'\0'))
    if tag == 'BF33':
        i = unbcd(get(v, '5A')); p = next((x for x in C["profiles"] if x[0] == i), None)
        if not p: return T(tag, T('80', b'\1'))
        if p[4]: return T(tag, T('80', b'\2'))
        C["profiles"].remove(p); C["free"] += 36000; receipt(0x10, i); return T(tag, T('80', b'\0'))
    if tag == 'BF29':
        p = next((x for x in C["profiles"] if x[0] == unbcd(get(v, '5A'))), None)
        if p: p[3] = (get(v, '90') or b'').decode()
        return T(tag, T('80', b'\0' if p else b'\1'))
    if tag == 'BF28': return T(tag, T('A0', *[meta(r) for r in C["receipts"]]))
    if tag == 'BF2B':
        n = int.from_bytes(get(v, 'A0', '80'), 'big'); return T(tag, T('A0', *[pending(r) for r in C["receipts"] if r[0] == n]))
    if tag == 'BF30':
        n = int.from_bytes(get(v, '80'), 'big'); C["receipts"] = [r for r in C["receipts"] if r[0] != n]; return T(tag, T('80', b'\0'))
    if tag == 'BF2E': C["session"] = 'challenge'; return T(tag, T('80', os.urandom(16)))
    if tag == 'BF38': C["session"] = 'auth'; C["matching"] = (get(v, 'A0', '80') or b'').decode(); return T(tag, T('A0', T('30', T('80', b'\1\2\3\4')), T('5F37', b'\0' * 64)))
    if tag == 'BF21': C["session"] = 'prepared'; C["cc"] = (get(v, '04') or b'').hex(); return T(tag, T('A0', T('30', T('80', b'\1\2\3\4')), T('5F37', b'\0' * 64)))
    if tag == 'BF36': C["load"] = []; return b''
    if tag in ('A0', 'A1', '88', 'A2', 'A3'): return b''
    if tag == '86':
        C["load"].append(v)
        if len(C["load"]) < 3: return b''
        i, n, pr = json.loads(b''.join(C["load"]).rstrip(b' '))
        err = 9 if any(p[0] == i for p in C["profiles"]) else 10 if C["free"] < 30000 else 0
        receipt(0x80, i, err)
        if not err: C["profiles"].append([i, n, pr, "", 0]); C["free"] -= 36000
        C["session"] = None
        return pending(C["receipts"][-1])
    if tag == 'BF41': C["session"] = None; C["sent"].append(['cancelSession', get(v, '81')[0]]); return T(tag, T('A0', T('30', T('80', b'\1\2\3\4'))))
    return None

class Uim:
    def __init__(self): self.buf, self.rest = {}, {}
    def apdu(self, ch, a):
        if C["kind"] != 'euicc' and a[1] != 0x70: return None
        if ch < 0 and a[1] != 0x70: ch = (a[0] & 3) if not a[0] & 0x40 else (a[0] & 15) + 4
        if a[1] == 0xA4: return b'\x90\0' if a[5:5 + a[4]].hex().upper() == C.get("aid", "A0000005591010FFFFFFFF8900000100") and C["kind"] == 'euicc' else b'\x6A\x82'
        if a[1] == 0x70: return b'\x90\0' if a[2] else b'\1\x90\0' if C.get("manage") else b'\x68\x81'
        if a[1] == 0xC0: r = self.rest.get(ch, b'')
        else:
            self.buf[ch] = self.buf.get(ch, b'') + a[5:5 + a[4]]
            if a[2] == 0x11: return b'\x90\0'
            b, self.buf[ch] = self.buf[ch], b''
            with M: r = command(b)
            if r is None: return b'\x6F\0'
        self.rest[ch] = r[240:]
        return r[:240] + (b'\x61' + bytes([min(255, len(self.rest[ch]))]) if self.rest[ch] else b'\x90\0')
def q(t, v): return bytes([t]) + len(v).to_bytes(2, 'little') + v
def serve(service):
    path = f'{DIR}/qmi-{service}.sock'
    if os.path.exists(path): os.unlink(path)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM); s.bind(path); u = Uim()
    while True:
        d, peer = s.recvfrom(65536)
        txn, msg = d[1:3], int.from_bytes(d[3:5], 'little'); t, i = {}, 7
        while i < len(d): n = int.from_bytes(d[i + 1:i + 3], 'little'); t[d[i]] = d[i + 3:i + 3 + n]; i += 3 + n
        err, out = 0, b''
        with M:
            if service == 11 and msg == 0x42:
                aid = t[0x10][1:].hex().upper() if 0x10 in t else None
                if C["kind"] == 'none': err = 26
                elif C["channels"] >= C.get("chmax", 19): err = 68
                elif aid is None: C["channels"] += 1; out = q(0x10, bytes([C["channels"]]))
                elif C["stale"] > 0: C["stale"] -= 1; err = 80
                elif C["kind"] != 'euicc' or aid != C.get("aid", "A0000005591010FFFFFFFF8900000100"): err, out = 1, q(0x11, b'\x6A\x82')
                else: C["channels"] += 1; out = q(0x10, b'\1') + q(0x11, b'\x90\0')
            elif service == 11 and msg == 0x3F:
                if C["channels"] > 0: C["channels"] -= 1
                elif C.get("stuck"): C["chmax"] = 19; C["stuck"] = 0
                else: err = 48
            elif service == 11 and msg in (0x30, 0x31):
                C["power"].append('on' if msg == 0x31 else 'off')
                if msg == 0x30: C["channels"] = 0
                if msg == 0x31 and C.get("freed"): C["chmax"] = 19
                if msg == 0x31 and C.get("cycle"): C["modem"] = (enabled() or [''])[0]
            elif service == 11 and msg == 0x47:
                ic = bcd(C["modem"]) if C["modem"] else b''; atr = bytes.fromhex('3B9F96C00A31FE45436706FF00000000000000'); row = lambda on: (2).to_bytes(4, 'little') + on.to_bytes(4, 'little') + bytes([on, len(ic)]) + ic
                out = q(0x10, b'\2' + row(1) + row(0)) + q(0x11, b'\2' + ((1).to_bytes(4, 'little') + bytes([2, len(atr)]) + atr + bytes([C["kind"] == 'euicc'])) * 2)
            elif service == 11 and msg == 0x2F:
                aid = bytes.fromhex('A0000000871002FF86FF0389FFFFFFFF'); out = q(0x10, b'\0\0' + b'\xff' * 6 + b'\1' + b'\1\1\x0a\x0a\0\1' + b'\2\7\0\0\0\0\x10' + aid + b'\0\3\3\x0a\1\3\x0a')
            elif service == 11 and msg == 0x41: out = q(0x10, b'\x13' + bytes.fromhex('3B9F96C00A31FE45436706FF00000000000000'))
            elif service == 3 and msg == 0x22 and t[1] == b'\1':
                D["nsm"] = "auto_select"
                if D.get("detached") != 'hard': D["detached"] = False
            elif service == 3 and msg == 0x4F:                      # the signal, from the modem itself
                nr, lte = D.get("sig", [-89, -98]); i = lambda v: v.to_bytes(2, 'little', signed=True)
                out = q(0x14, b'\xc4\xf5' + i(lte) + i(35)) + q(0x17, i(nr) + i(5)) + q(0x18, i(-12))
            elif service == 3 and msg == 0x31: out = q(0x11, b'\2' + b'\x08' + (122).to_bytes(2, 'little') + (1550).to_bytes(4, 'little') + b'\x0c' + (269).to_bytes(2, 'little') + (633984).to_bytes(4, 'little'))
            elif service == 2 and msg == 0x2D: out = q(1, bytes([C["mode"]]))
            elif service == 2 and msg == 0x2E:
                if C["mode"] == 1 and t[1][0] == 0: D["stuck"] = max(0, D.get("stuck", 0) - 1)     # the radio must be restarted so often until the network lets it in
                if C["mode"] == 1 and t[1][0] == 0: D["detached"] = False       # the radio back on finds the network again
                C["mode"] = t[1][0]; C["power"].append('radio%d' % C["mode"])
                if C["mode"] == 1: D["links"]["zte_mwan2"] = False
        if service == 11 and msg == 0x3B:
            
            r = u.apdu(t[0x10][0] if 0x10 in t else -1, t[2][2:]); C["steps"] = t[0x11][0] if 0x11 in t else None
            if r is None: err = 48
            else:
                # as the real modem: an answer it has to collect itself must not be long
                if C["steps"] != 0 and r[-2:-1] == b'\x61':
                    ch = t[0x10][0]; full = r[:-2] + u.rest[ch]; u.rest[ch] = b''; r = full + b'\x90\0'
                if len(r) > C.get("longest", 4000): err, r = 68, None
                if r is not None: out = q(0x10, len(r).to_bytes(2, 'little') + r)
        body = q(2, (1 if err else 0).to_bytes(2, 'little') + err.to_bytes(2, 'little')) + out
        s.sendto(b'\4\0\0\x51\0\0\0', peer)          # an indication in between, to be skipped
        s.sendto(b'\2' + txn + d[3:5] + len(body).to_bytes(2, 'little') + body, peer)

b64 = lambda b: base64.b64encode(b).decode()
SIG, CERT = b64(T('5F37', b'\0' * 64)), b64(T('30', b'\1'))
def server(url, body):
    """the operator: what it does depends on the matching ID"""
    u = urllib.parse.urlparse(url); ep = u.path.rsplit('/', 1)[1]; ok = lambda **k: (200, {"header": {"functionExecutionStatus": {"status": "Executed-Success"}}, **k})
    no = lambda s, r, m: (200, {"header": {"functionExecutionStatus": {"status": "Failed", "statusCodeData": {"subjectCode": s, "reasonCode": r, "message": m}}}})
    C["sent"].append([ep, u.hostname])
    if C.get("offline"): return 6, None
    if u.hostname.startswith('dead'): return 7, None
    if u.hostname.startswith('tls'): return 60, None
    if ep == 'handleNotification': return (204, None) if not u.hostname.startswith('deaf') else (500, {})
    if ep == 'cancelSession': return ok()
    m = C.get("matching", '')
    if ep == 'initiateAuthentication': return ok(transactionId="01020304", serverSigned1=b64(T('30', T('80', b'\1\2\3\4'))), serverSignature1=SIG, euiccCiPKIdToBeUsed=b64(T('04', b'\1' * 20)), serverCertificate=CERT)
    if ep == 'authenticateClient':
        if m == 'USED': return no('8.2.6', '3.8', 'Refused')
        if m == 'OLD': return no('8.8.5', '4.10', 'Expired')
        if m == 'ODD': return no('9.9.9', '1.1', 'Something "odd" <b>')
        return ok(profileMetadata=b64(T('BF25', T('5A', bcd('8944110000000000999')), T('91', 'Example Mobile'.encode()), T('92', '出国流量 5GB'.encode()), T('95', b'\2'))), smdpSigned2=b64(T('30', T('80', b'\1\2\3\4'), T('01', b'\xFF' if m.startswith('CC') else b'\0'))), smdpSignature2=SIG, smdpCertificate=CERT)
    if ep == 'getBoundProfilePackage':
        if m.startswith('CC') and C["cc"] != hashlib.sha256(hashlib.sha256(b'1234').digest() + b'\1\2\3\4').hexdigest(): return no('8.2.7', '3.8', 'Refused')
        iccid = '8985200000000000456' if m == 'DUP' else '8944110000000000999'
        p = json.dumps([iccid, '出国流量 5GB', 'Example Mobile']).encode().ljust(3000); third = len(p) // 3
        return ok(transactionId="01020304", boundProfilePackage=b64(T('BF36', T('BF23', T('82', b'\1')), T('A0', T('87', b'\0' * 20)), T('A1', T('88', b'\0' * 100), T('88', b'\0' * 40)), T('A3', T('86', p[:third]), T('86', p[third:2 * third]), T('86', p[2 * third:])))))
    return 404, {}

# the two 4G modules' own message stores, behind the vendor's web server: /m1/goform/... is V3E2 (card 2), /m2/... V3E1 (card 3)
u16 = lambda t: t.encode('utf-16-be').hex().upper()
def wire(id, num, text, date, tag='1'): return {"id": str(id), "number": num, "content": u16(text), "tag": str(tag), "date": date, "draft_group_id": "", "received_all_concat_sms": "1", "concat_sms_total": "0", "concat_sms_received": "0", "sms_class": "4"}
D["mods"] = {"1": {"msgs": [wire(1, '10086', '【中国移动】您本月套餐内流量剩余 18.6GB，语音剩余 120 分钟。', '26,12,16,20,41,07,+32')]}, "2": {"msgs": []}}
D["sms1"] = [{"id": 48, "num": "10010", "date": "12-17 09:12", "received_at": 1797469920, "unread": 1, "tag": 1, "text": "【中国联通】您已成功登录联通手机营业厅。"}, {"id": 47, "num": "10010", "date": "12-16 18:20", "unread": 0, "text": "余额 42.70 元"}]
# their network choice and APN. "net": deaf = the web server takes the order and nobody does it; noat = the AT port is silent; refuses = codes the network turns down;
# "good": the APNs that get a connection (automatic always does); vpush: the device's store reaches the module
NETS4 = [["2", "CHINA MOBILE", "46000", "7"], ["1", "CHN-UNICOM", "46001", "7"], ["3", "CHN-CT", "46011", "7"]]
for _w in "12": D["mods"][_w].update(net={"mode": 0, "plmn": "46000", "status": "", "result": "", "contents": "", "seq": []}, apn={"mode": "auto", "apn": "cmnet", "user": "", "conf": {}}, good=["cmnet", "cmiot", "corp.iot"], vpush=True, orders=[], cfun=1)
D["vapn"] = {s: {"mode": 0, "on": "m1", "list": [{"profileId": "m1", "profilename": "default", "wanapn": a}]} for s, a in (("201", "cmnet"), ("101", "ctnet"), ("1", "3gnet"))}
LINK4 = {"1": "zte_mwan4", "2": "zte_mwan3"}
def ready4(w):
    m = D["mods"][w]; a = m.get("apn")
    return not a or bool(m["net"]["plmn"] and (a["mode"] == "auto" or a["apn"] in m["good"] and (a["apn"] != "corp.iot" or a["user"] == "joe")))
def redial(w): D["links"][LINK4[w]] = ready4(w)
def register(w, code):
    n = D["mods"][w]["net"]
    if code in n.get("refuses", ["46011"]) or code not in [x[2] for x in NETS4]: n["plmn"] = ""; redial(w); return False
    n.update(mode=1, plmn=code); redial(w); return True
# each module's own card, reached over its AT port. "csim"/"ccho": ok, or refused; "longest": bytes of an answer the port can pass on; "gather": the module
# collects a long answer itself; "silent": it never names its card; "lands": after a switch the new number finds a network only with these left automatic
def card4(eid, modem, *more): return {**json.loads(json.dumps(C)), "eid": eid, "modem": modem, "profiles": [[modem, "本地卡", "Local", "", 1], *more], "csim": "ok", "ccho": "ok", "quotes": False, "longest": 262, "gather": False, "silent": False, "used": [], "ats": []}
E4 = {"1": card4("89049032000002000000022222222222", "8986021234567890124", ["8985200000000000222", "Asia Data", "Airalo", "", 0]), "2": card4("89049032000003000000033333333333", "8986031234567890125", ["8985200000000000333", "Euro Data", "Orange", "", 0], ["8985200000000000456", "Travel Asia 10GB", "Airalo", "", 0])}
U4 = {}
def loaded(w):                          # the module works with another number now
    if D["modems"][int(w)]["iccid"] == E4[w]["modem"]: return
    D["modems"][int(w)]["iccid"] = E4[w]["modem"]; n = D["mods"][w]["net"]; n["plmn"] = "" if n["mode"] else "46000"; redial(w)
def sim4(w, c):
    global C
    e = E4[w]; m = D["mods"][w]; own = C; e["sent"] = C["sent"]; C = e
    try:
        e["ats"].append(c.split("=")[0]); err = "\r\nERROR\r\n"; good = "\r\nOK\r\n"; u = U4.setdefault(w, Uim())
        if c.startswith("AT+CFUN="):
            e["power"].append(c[8:])
            if c[8:] == "0": e["channels"] = 0; U4[w] = Uim()
            elif e.get("cycle"): e["modem"] = (enabled() or [""])[0]; loaded(w)
            return good
        if e["kind"] == "none": return "\r\n+CME ERROR: 10\r\n"
        if c == "AT+CIMI": return "\r\n46001%s\r\n\r\nOK\r\n" % e["modem"][-10:]
        way = "csim" if c.startswith("AT+CSIM=") else "ccho"
        if e[way] != "ok": return err if e[way] == "refused" else "\r\n+CME ERROR: %s\r\n" % e[way]
        if c.startswith("AT+CCHO="):
            if e["stale"] > 0: e["stale"] -= 1; return "\r\n+CME ERROR: SIM busy\r\n"
            if e["kind"] != "euicc" or c.split('"')[1] != e.get("aid", "A0000005591010FFFFFFFF8900000100"): return "\r\n+CME ERROR: 22\r\n" if e["quotes"] else "\r\n+CME ERROR: SIM wrong\r\n"
            e["channels"] += 1; e["used"].append("ccho"); return "\r\n+CCHO: 1\r\n\r\nOK\r\n" if e["quotes"] else "\r\n1\r\nOK\r\n"
        if c.startswith("AT+CCHC="): e["channels"] = max(0, e["channels"] - 1); return good
        if ('"' in c) != e["quotes"]: return "\r\n+CME ERROR: command syntax error\r\n"
        n, h = c.split("=")[1].split(",")[-2:]; a = bytes.fromhex(h.strip('"')); assert int(n) == len(a) * 2, c
        if way == "csim" and a[1] == 0x70:
            if a[2] == 0x80: e["channels"] = max(0, e["channels"] - 1); r = b"\1\xBF\x3E\3\x10\x89" + b"\4" * 252
            elif e["channels"] >= e.get("chmax", 3): r = b"\x6A\x81"
            else: e["channels"] += 1; r = b"\x01\x90\0"
        elif a[1] == 0xA4:
            assert a[0] == 1, a.hex(); aid = a[5:5 + a[4]].hex().upper()
            r = b"\x61\x20" if e["kind"] == "euicc" and aid == e.get("aid", "A0000005591010FFFFFFFF8900000100") else b"\x6A\x82"
            if e["stale"] > 0: e["stale"] -= 1; r = b"\x6A\x82"
            if r[0] == 0x61: e["used"].append("csim")
        else:
            if e["channels"] < 1 or way == "csim" and a[0] & 3 != 1: return err
            ask = a[4] or 256 if a[1] == 0xC0 else 0; ch = 1; old = u.rest.get(ch, b"") if ask else b""; was = (enabled() or [""])[0]
            if ask: r = old[:ask]; u.rest[ch] = old[ask:]; r += b"\x61" + bytes([min(255, len(u.rest[ch]))]) if u.rest[ch] else b"\x90\0"
            else:
                r = u.apdu(ch, a)
                if r is None: return err
                if r[:-2]: u.rest[ch] = r[:-2] + u.rest[ch]; r = b"\x61" + bytes([min(255, len(u.rest[ch]))])       # over T=0 the card only says how much there is
                if e["gather"] and r[0] == 0x61: r = u.rest[ch] + b"\x90\0"; u.rest[ch] = b""
            if (enabled() or [""])[0] != was: e["channels"] = 0; loaded(w) if e["follow"] else None      # the card starts anew
            if len(r) > e["longest"] and not e["gather"]:
                if ask: u.rest[ch] = old
                return err
        return '\r\n+%s: %d,"%s"\r\n\r\nOK\r\n' % ("CSIM" if way == "csim" else "CGLA", len(r) * 2, r.hex().upper())
    finally:
        for k in ("matching", "cc"):
            if k in e: own[k] = e[k]
        C = own
def at4(w, c):
    if c.startswith(("AT+CSIM=", "AT+CCHO=", "AT+CGLA=", "AT+CCHC=", "AT+CFUN=")) or c == "AT+CIMI": return "" if D["mods"][w]["net"].get("noat") else sim4(w, c)
    m = D["mods"][w]; n = m["net"]; m["orders"].append(c)
    if n.get("noat"): return ""
    if c.startswith("AT+ZGETMNWINFO="):
        if D.get("nowinfo"): return "\r\nERROR\r\n"
        v = {"1": "PLMN:46001,NP:China Unicom,CI:1234567,PCI:101,FREQ:38400,DOMAIN:PS_ONLY,ROAM:International,LAC:12345,BAND:LTE BAND 39,SIGBAR:4,RSRP:-87,RSRQ:-9,RSSI:-60,SNR:12.0",
             "2": "PLMN:46000,NP:China Mobile Communication Corp.,CI:7654321,PCI:202,FREQ:1650,DOMAIN:PS_ONLY,ROAM:Home,LAC:12345,BAND:LTE BAND 3,SIGBAR:3,RSRP:-98,RSRQ:-11,RSSI:-70,SNR:4.5"}[w]
        return f"\r\n+ZGETMNWINFO: Slot:1_0,NS:Only_LTE,NT:LTE,{v},BL:0x1e20a0800d7,CREJ:,PREJ:,OP:ONLINE,BW:20\r\n\r\nOK\r\n"    # as the device answered on 12-24
    if c == "AT+COPS?": return "\r\n+COPS: %d%s\r\n\r\nOK\r\n" % (n["mode"], ',2,"%s",7' % n["plmn"] if n["plmn"] else "")
    if c == "AT+COPS=?":
        if n.get("empty"): return "\r\n+COPS: ,,(0,1,2,3,4),(0,1,2)\r\n\r\nOK\r\n"
        return "\r\n+COPS: " + ",".join('(%s,"%s","%s","%s",%s)' % (a, b, b[:4], c_, d) for a, b, c_, d in NETS4) + ",,(0,1,2,3,4),(0,1,2)\r\n\r\nOK\r\n"
    if c == "AT+COPS=0": n.update(mode=0, plmn="46000"); redial(w); return "\r\nOK\r\n"
    if c.startswith("AT+COPS=1,2,"): return "\r\nOK\r\n" if register(w, c.split('"')[1]) else "\r\n+CME ERROR: 30\r\n"
    if c == "AT+CPIN?": return "\r\n+CME ERROR: 10\r\n" if m.get("nosim") else "\r\n+CPIN: READY\r\n\r\nOK\r\n"
    return "\r\nOK\r\n"
def net4(w, c, q):
    m = D["mods"][w]; n = m["net"]; a = m["apn"]
    if c == "m_netselect_status": return {c: n["seq"].pop(0) if len(n["seq"]) > 1 else n["status"]}
    v = {"sim_iccid": "" if E4[w]["silent"] or E4[w]["kind"] == "none" else E4[w]["modem"], "net_select_mode": "manual_select" if n["mode"] else "auto_select", "net_select": "Only_LTE", "m_netselect_contents": n["contents"], "m_netselect_result": n["result"], "apn_mode": a["mode"], "wan_apn": "cmnet" if a["mode"] == "auto" else a["apn"], "ppp_username": a["user"], "network_type": "LTE" if n["plmn"] else "NO_SERVICE"}
    return {k: v.get(k, a["conf"].get(k[10:], "") if k.startswith("APN_config") else "") for k in c.split(",")}
def order4(w, f):
    m = D["mods"][w]; n = m["net"]; a = m["apn"]; g = f["goformId"]; m["orders"].append(f)
    if n.get("norefuse") is False: return {"result": "failure"}
    if n.get("deaf"): return {"result": "success"}
    if g == "SCAN_NETWORK": n.update(seq=["manual_selecting"] * 3 + ["manual_selected"], status="manual_selected", contents="" if n.get("empty") else ";".join(",".join(x) + (",1" if x[2] == "46001" else "") for x in NETS4))
    if g == "SET_NETWORK": n["result"] = "manual_success" if register(w, f["NetworkNumber"]) else "manual_fail"
    if g == "SET_BEARER_PREFERENCE": n.update(mode=0, plmn="46000"); redial(w)
    if g == "APN_PROC_EX":
        if f.get("apn_mode") == "auto" and not f.get("apn_action"): a.update(mode="auto", apn="", user=""); redial(w)
        elif f["apn_action"] == "save": a["conf"][f["index"]] = "($)".join([f["profile_name"], f["wan_apn"], "manual", f["wan_dial"], f["ppp_auth_mode"], f["ppp_username"], f["ppp_passwd"], f["pdp_type"], "auto", "", "auto", "", ""])
        elif f["apn_action"] == "set_default": p = a["conf"][f["index"]].split("($)"); a.update(mode="manual", apn=p[1], user=p[5]); redial(w)
    return {"result": "success"}
def vapn(act, p):
    s = str(p.get("slot_id")); v = D["vapn"].get(s); w = {"201": "1", "101": "2"}.get(s)
    if not v or D.get("vapn_refuse"): return False
    if act == "apn.set_mode": v["mode"] = p["mode"]
    elif act == "apn.enable": v["on"] = p["profile_id"]
    elif act == "apn.modify":
        x = next((x for x in v["list"] if x["profileId"] == p["profile_id"]), None)
        if not x or set(p) - {"slot_id", "profile_id", "name", "apn"}: return False
        x.update(profilename=p["name"], wanapn=p["apn"])
    else: return False
    if w and D["mods"][w]["vpush"]:
        x = next((x for x in v["list"] if x["profileId"] == v["on"]), {}); D["mods"][w]["apn"].update(mode="manual" if v["mode"] else "auto", apn=x.get("wanapn", "") if v["mode"] else "", user=""); redial(w)
    return True
def goform(which, path, form):
    m = D["mods"][which]; q = {k: v[0] for k, v in urllib.parse.parse_qs(urllib.parse.urlparse(path).query, keep_blank_values=True).items()}
    m.setdefault("log", []).append(form if form else q.get("cmd"))
    if m.get("locked"): return {"loginfo": ""} if q.get("cmd") == "loginfo" else {q.get("cmd", "result"): ""}
    if not form:
        c = q["cmd"]; own = [x for x in m["msgs"] if not x.get("sim")]
        if c == 'sms_capacity_info': return {"sms_nv_total": "100", "sms_sim_total": "40", "sms_nvused_total": str(len(own)), "sms_nv_rev_total": str(sum(x["tag"] in '01' for x in own)), "sms_nv_send_total": str(sum(x["tag"] in '23' for x in own)), "sms_nv_draftbox_total": "0", "sms_sim_rev_total": str(len(m["msgs"]) - len(own)), "sms_sim_send_total": "0", "sms_sim_draftbox_total": "0"}
        if c == 'sms_data_total':
            if q["order_by"] != 'order by id desc' or q["tags"] != '10': return {"messages": []}
            l = sorted((x for x in m["msgs"] if bool(x.get("sim")) == (q["mem_store"] == '0')), key=lambda x: -int(x["id"])); n = int(q["data_per_page"]); a = int(q["page"]) * n
            return {"messages": l[a:a + n]}
        if c == 'RD': return {"RD": m.setdefault("rd_now", hashlib.md5(str(time.time()).encode()).hexdigest()) if m.get("sign") else ""}
        if c.startswith('network_type,signalbar,'): return {"network_type": "LTE", "signalbar": "4", "lte_rsrp": "-90", "lte_rsrq": "-9", "lte_rssi": "-60", "lte_snr": "10.0", "simcard_roam": "Home", "wan_active_band": "LTE BAND 3", "network_provider": "China Mobile", "rmcc": "460", "rmnc": "0"}
        if c == 'wa_inner_version,cr_version': return {"wa_inner_version": "BD_V3E_V1.0.0B02", "cr_version": "CR_V3E"}
        if c == 'sms_cmd_status_info':
            if m.get("mute") or m.get("svc", 'up') != 'up': return {"messages": []}          # what the user's module says while nothing was ever sent
            m["polls"] = m.get("polls", 0) + 1; r = m.get("end", '3') if m["polls"] > 1 else '1'
            return {"sms_cmd": q["sms_cmd"], "sms_cmd_status_result": r}
        return net4(which, c, q)
    f = {k: v[0] for k, v in urllib.parse.parse_qs(form, keep_blank_values=True).items()}
    if m.get("sign"):
        a, b = "BD_V3E_V1.0.0B02", "CR_V3E"; rd = m.pop("rd_now", ""); h = lambda n, t: n(t.encode()).hexdigest()
        want = {"md5": h(hashlib.md5, h(hashlib.md5, a + b) + rd), "swap": h(hashlib.md5, h(hashlib.md5, b + a) + rd), "sha": h(hashlib.sha256, h(hashlib.sha256, a + b).upper() + rd).upper()}[m["sign"]]
        if f.get("AD") != want: return {"result": "failure"}
    if m.get("refuse"): return {"result": "failure"}
    m["polls"] = 0; g = f["goformId"]
    if g not in ('SEND_SMS', 'DELETE_SMS', 'SET_MSG_READ'): return order4(which, f)
    if m.get("svc", 'up') != 'up' and g in ('SEND_SMS', 'DELETE_SMS', 'SET_MSG_READ'): return {"result": "success"}     # the web server says so, and nobody is there to do it
    if g == 'SEND_SMS':
        n = max([int(x["id"]) for x in m["msgs"]] + [0]) + 1; bad_ = m.get("end", '3') != '3'
        m.setdefault("sent", []).append({"to": f["Number"], "text": bytes.fromhex(f["MessageBody"]).decode('utf-16-be'), "enc": f["encode_type"], "time": f["sms_time"]})
        m["msgs"].append({**wire(n, f["Number"], bytes.fromhex(f["MessageBody"]).decode('utf-16-be'), f["sms_time"].replace(';', ','), 3 if bad_ else 2)})
    ids = [i for i in f.get("msg_id", "").split(';') if i]
    if g == 'DELETE_SMS' and "wears" in m:          # obeys that many times, then only says so
        if not m["wears"]: return {"result": "success"}
        m["wears"] -= 1
    if g == 'DELETE_SMS' and not m.get("deaf"): m["msgs"] = [x for x in m["msgs"] if x["id"] not in ids]
    if g == 'SET_MSG_READ' and not m.get("deaf"):
        for x in m["msgs"]: x["tag"] = f["tag"] if x["id"] in ids else x["tag"]
    return {"result": "success"}

class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, code, o):
        b = json.dumps(o).encode(); self.send_response(code); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path[3:7] == '/at?':
            with M: b = at4(self.path[2], urllib.parse.unquote(self.path[7:])).encode()
            self.send_response(200); self.send_header('content-length', str(len(b))); self.end_headers(); self.wfile.write(b); return
        if self.path[:3] in ('/m1', '/m2'): return self.module(None)
        with M:
            if self.path.startswith('/dev/'): D.update(json.loads(urllib.parse.unquote(self.path[5:]))); return self.out(200, D)
            if self.path == '/exit': return self.out(200, {"ip": "203.0.113.9", "city": "Tokyo", "country": "JP", "org": "AS64500 Example Net"})
            if self.path == '/state': return self.out(200, state())
            if self.path == '/mwan3': D["stuck_routes"] = 0; D["calls"].append(["mwan3"]); return self.out(200, {})
            if self.path.startswith('/test/'): C.update(json.loads(urllib.parse.unquote(self.path[6:]))); return self.out(200, {k: v for k, v in C.items() if k not in ('load',)})
            if self.path.startswith('/test4/'):
                w = self.path[7]; E4[w].update(json.loads(urllib.parse.unquote(self.path[9:]))); return self.out(200, {k: v for k, v in E4[w].items() if k != 'load'})
            if self.path == '/version': return self.out(200 if self.headers.get('authorization') == 'Bearer good-token' else 401, {"version": "0.10.84"})
        self.out(404, {})
    def module(self, form):
        w = self.path[2]
        if D["mods"][w].get("down"): return self.close()
        if not (self.headers.get('referer') or '').endswith('/index.html'): return self.out(403, {})
        with M: o = goform(w, self.path[3:], form)
        b = json.dumps(o).encode(); self.wfile.write(b'HTTP/1.1 200 OK\r\nServer: GoAhead-Webs\r\nContent-Type: text/html; charset=UTF-8\r\n' + (b'Content-Length: %d\r\n' % len(b) if w == '1' else b'') + b'\r\n' + b); self.wfile.flush()
        if w == '1': time.sleep(.05)
        self.close_connection = True
    def close(self): self.connection.shutdown(socket.SHUT_RDWR); self.close_connection = True
    def do_POST(self):
        b = self.rfile.read(int(self.headers.get('content-length', 0)))
        if self.path[:3] in ('/m1', '/m2'): return self.module(b.decode())
        with M:
            if self.path == '/ubus/call':
                j = json.loads(b)
                if j["method"] == 'get_v3t_sim_info': return self.out(200, {"ok": True, "result": {f"v3t_{3 - int(w)}_{k}": v for w, e in E4.items() for k, v in (("st_slot", e["src"]), ("sim_iccid", "" if e["silent"] else e["modem"]), ("sim_imsi", "x"))}})
                if j["service"] == "zte_nwinfo_api" and D.get("nwgone"): D["nwasked"] = D.get("nwasked", 0) + 1; return self.out(502, {"ok": False, "error": "Not found"})
                return self.out(200, {"ok": True, "result": {"st_slot": C["src"], "current_sim_slot": str(int(C["src"] or 0) + 1), "sim_iccid": C["modem"], "sim_imsi": "x"}} if j["method"] == 'get_sim_info' else {"ok": True, "result": vendor(j["service"], j["method"], j["args"])})
            if self.path == '/control':
                j = json.loads(b); D["calls"].append(["control", j["action"], j["params"]])
                if j["action"].startswith('cooling.'): return self.out(200, datad('/control', b) or {"ok": False})
                if j["action"].startswith('apn.'): return self.out(200, {"ok": vapn(j["action"], j["params"])})
                p = j["params"]; ids = str(p.get("ids", "")).split(';')
                if j["action"] == 'sms.delete' and not D.get("stuck1"): D["sms1"] = [x for x in D["sms1"] if str(x["id"]) not in ids]
                if j["action"] == 'sms.mark_read':
                    for x in D["sms1"]:
                        if str(x["id"]) in ids: x["unread"] = 0; x.pop("tag", 0)
                if j["action"] == 'wifi.guest.set': D["guest"] = j["params"]["enabled"]
                if j["action"] == 'band.set_nr_sa':
                    if D["tune"]["refuse"]: return self.out(200, {"ok": False, "error": {"code": "operation_busy"}})
                    D["tune"]["bands"] = j["params"]["bands"]; D["tune"]["sets"].append(j["params"]["bands"])
                return self.out(200, {"ok": True})
            if self.path.startswith('/server?'): code, o = server(urllib.parse.unquote(self.path[8:]), b); return self.out(200, {"code": code, "body": o})
        self.out(404, {})
for n in (11, 2, 3): threading.Thread(target=serve, args=(n,), daemon=True).start()
http.server.ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
