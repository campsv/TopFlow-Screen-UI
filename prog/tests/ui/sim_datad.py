#!/usr/bin/env python3
"""Stateful zwrt-datad stand-in for the simulator (MU5252).

Keeps Wi-Fi, guest, APN, black list, SMS and plan settings, and refuses what
zwrt-datad 0.10.79 refuses (checks copied from rust/src/control.rs, sms.rs and
apn_targets.rs). usage: sim_datad.py PORT LOG STATE.json
Extra GET /test/<json> merges settings for a test: {"fail":"action","code":"x"},
{"state":{...}}.
"""
import http.server, json, re, sys, threading, time, urllib.parse
PORT, LOG = int(sys.argv[1]), sys.argv[2]
S = json.load(open(sys.argv[3], encoding="utf-8"))
L = threading.RLock()
W = {"main_2g": {"ssid": "TopFlow-5G", "key": "topflow2026", "encryption": "sae-mixed", "disabled": "0", "hidden": "0"},
     "main_5g": {"ssid": "TopFlow-5G", "key": "topflow2026", "encryption": "sae-mixed", "disabled": "0", "hidden": "0"},
     "guest_2g": {"ssid": "TopFlow-Guest", "key": "guest12345", "encryption": "psk2+ccmp", "disabled": "1", "hidden": "0"},
     "guest_5g": {"ssid": "TopFlow-Guest", "key": "guest12345", "encryption": "psk2+ccmp", "disabled": "1", "hidden": "0"}}
G = {"time": 0, "busy_until": 0}
APN = {s: {"mode": 0, "on": "", "auto": a, "list": l} for s, a, l in (
    (1, "cmhk", [{"profileId": "p1", "profilename": "CMHK", "wanapn": "cmhk"}, {"profileId": "p2", "profilename": "物联网 <专网>", "wanapn": "iot.corp"}]),
    (101, "cmhk", [{"profileId": "m1", "profilename": "default", "wanapn": "cmhk"}]),
    (201, "mobile", [{"profileId": "m1", "profilename": "default", "wanapn": "mobile"}]))}
T = {"fail": "", "code": "device_call_failed", "delay": 0}
TOKEN = "test-token-123"
R = {"2g": {"channel": "0", "width": 20, "pct": 100}, "5g": {"channel": "36", "width": 80, "pct": 80}}
CH = {"2g": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13], "5g": [0, 36, 40, 44, 48, 52, 56, 60, 64, 149, 153, 157, 161, 165]}
CP = {"off": False, "hold": True}
REC = {"config": {"enabled": False, "interval_seconds": 60, "failure_threshold": 4, "cooldown_seconds": 300, "max_redials": 3, "reboot_after_failures": False,
                  "probe_urls": ["https://example.com/", "https://cp.cloudflare.com/generate_204"]}, "status": "disabled", "redials": 0}
NAT = {"last": None}
HIST = [{"date": time.strftime("%Y-%m-%d", time.localtime(time.time() - 86400 * i)), "bytes": int((1 + (i * 37 % 11)) * 4e8)} for i in range(39, -1, -1)]
S["reboot_schedule"] = {"supported": True, "enabled": False, "time": "00:00", "oem_conflict": False}
S["speedtest"] = {"supported": True, "state": "idle", "received_bytes": 0, "elapsed_ms": 0, "average_mbps": None}


class Bad(Exception):
    pass


def need(ok, msg="invalid"):
    if not ok:
        raise Bad(msg)


def reload_wifi():
    G["busy_until"] = time.time() + 4


def speed():
    for i in range(1, 11):
        time.sleep(.3)
        with L:
            if S["speedtest"]["state"] != "running":
                return
            S["speedtest"].update(received_bytes=i * 5242880, elapsed_ms=i * 300)
    with L:
        S["speedtest"].update(state="completed", average_mbps=139.8)


def control(a, p):
    blocked = S["clients"]["blocked"]
    if a == "wifi.status":
        return {k: W[k] for k in ("main_2g", "main_5g")}
    if a == "wifi.state":
        return {"busy": time.time() < G["busy_until"], "module": {"enabled": True, "user_enabled": True},
                "radios": [{"band": b, "enabled": W["main_" + b]["disabled"] == "0", "width": R[b]["width"], "widths": [20, 40] if b == "2g" else [20, 40, 80, 160]} for b in ("2g", "5g")], "aps": []}
    if a == "wifi.guest.status":
        on = W["guest_5g"]["disabled"] == "0"
        return {"guests": [{"section": "guest_" + b, "band": b, "enabled": on, "ssid": W["guest_" + b]["ssid"], "encryption": W["guest_" + b]["encryption"],
                            "active_time_minutes": G["time"], "left_seconds": G["time"] * 60 - 100 if on and G["time"] else None, "clients": 1 if on else 0} for b in ("2g", "5g")],
                "active_time_minutes": G["time"], "active_time_supported": True, "active_time_options": [0, 120, 240, 480, 720], "management_access": False}
    if a == "wifi.guest.set":
        need(p)
        if "enabled" in p:
            need(isinstance(p["enabled"], bool))
            for b in ("2g", "5g"):
                W["guest_" + b]["disabled"] = "0" if p["enabled"] else "1"
        if "active_time" in p:
            need(p["active_time"] in (0, 120, 240, 480, 720)); G["time"] = p["active_time"]
        reload_wifi(); return {"changed": True}
    if a == "wifi.configure":
        need(p.get("section") in W and len(p) > 1)
        for k, v in p.items():
            if k == "section": continue
            need(isinstance(v, str))
            if k == "ssid": need(0 < len(v.encode()) <= 32 and "\n" not in v)
            elif k == "key": need(v == "" or 8 <= len(v.encode()) <= 63)
            elif k == "encryption": need(v in ("none", "psk2+ccmp", "sae-mixed", "sae", "psk2"))
            else: need(False)
        need(time.time() >= G["busy_until"], "reload while busy")
        for k, v in p.items():
            if k != "section": W[p["section"]][k] = v
        if p["section"] == "main_5g" and "ssid" in p: S["wlan"]["ssid"] = p["ssid"]
        reload_wifi(); return {"section": p["section"], "changed": True, "verified": True}
    if a in ("client.block", "client.unblock", "client.rename"):
        need(re.fullmatch(r"([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}", p.get("mac", "")))
        m = p["mac"].lower()
        if a == "client.rename":
            need(isinstance(p.get("hostname"), str) and p["hostname"])
            for c in S["clients"]["list"]:
                if c["mac"].lower() == m: c["name"] = p["hostname"]
        elif a == "client.block":
            blocked.append(m); S["clients"]["list"] = [c for c in S["clients"]["list"] if c["mac"].lower() != m]; reload_wifi()
        else:
            blocked[:] = [x for x in blocked if x != m]; reload_wifi()
        return {"mac": m}
    if a == "sms.delete":
        ids = p["ids"].split(";"); need(ids[-1] == "" and all(i.isdigit() for i in ids[:-1]))
        S["sms"]["list"] = [m for m in S["sms"]["list"] if str(m["id"]) not in ids]; return {}
    if a == "sms.mark_read":
        for m in S["sms"]["list"]:
            if f"{m['id']};" == p["ids"]: m["unread"] = 0
        S["sms"]["unread"] = sum(m["unread"] for m in S["sms"]["list"]); return {}
    if a == "sms.send_raw":
        need(re.fullmatch(r"\+?\d{1,32}", p["number"]) and re.fullmatch(r"([0-9A-F]{4})+", p["message_hex"]) and re.fullmatch(r"[0-9;+-]+", p["sms_time"]))
        text = bytes.fromhex(p["message_hex"]).decode("utf-16-be")
        S["sms"]["list"].insert(0, {"id": 90, "num": p["number"], "date": "12-17 14:05", "unread": 1, "text": "收到指令 " + text + "。剩余流量 61.4GB。"})
        S["sms"]["unread"] += 1; return {}
    if a in ("cooling.fan.set_mode", "cooling.fan.set_curve"):      # zwrt-datad rust/src/cooling.rs
        c = S["cooling"]; f = c["fan"]
        if a.endswith("mode"): need(p.get("mode") in ("automatic", "custom", "always_on")); f.update(mode=p["mode"], always_on=p["mode"] == "always_on")
        else:
            q = [(x["temperature"], x["pwm"]) for x in p["points"]]
            need(2 <= len(q) <= 8 and all(20 <= t <= 80 and 0 <= v <= 255 for t, v in q) and all(a[0] < b[0] and a[1] <= b[1] for a, b in zip(q, q[1:])))
            c["custom_curve"] = [{"temperature_celsius": t, "pwm": v, "speed_percent": (v * 100 + 127) // 255} for t, v in q]
            if not f["always_on"]: f["mode"] = "custom"
        t = f["temperature_celsius"]; q = [(x["temperature_celsius"], x["pwm"]) for x in c["custom_curve"]]
        f["pwm"] = 128 if f["always_on"] else 76 if f["mode"] == "automatic" else next((y + (t - x) * (v - y) // (u - x) for (x, y), (u, v) in zip(q, q[1:]) if x <= t <= u), 0)
        f["speed_percent"] = (f["pwm"] * 100 + 127) // 255; return {"mode": f["mode"]}
    if a == "cellular.connect": S["net"]["wan_status"] = "ipv4_connected"; return {}
    if a == "cellular.disconnect": S["net"]["wan_status"] = "disconnected"; return {}
    if a == "cellular.set":
        need(set(p) <= {"enabled", "roaming", "connect_mode"} and p.get("roaming") in (0, 1)); S["net"]["roaming_allowed"] = p["roaming"]; return {}
    if a == "traffic.set_limit":
        need(type(p.get("enabled")) is int and p["enabled"] in (0, 1) and 0 <= p.get("ratio", 0) <= 100)
        lim = S["traffic"]["limit"]
        if p["enabled"]:
            need(isinstance(p.get("value"), str) and p["value"].isdigit() and 0 < int(p["value"]) <= 100 << 40 and p.get("type") in (1, 2, 3))
            lim.update(value=p["value"], type=p["type"], ratio=p.get("ratio", lim["ratio"]))
        lim["enable"] = p["enabled"]; return {}
    if a == "traffic.set_clear_day":
        need(type(p.get("day")) is int and 1 <= p["day"] <= 31); S["traffic"]["clear_day"] = {"enable": 1, "clearday": p["day"]}; return {}
    if a == "traffic.calibrate":
        need(isinstance(p.get("value"), str) and p["value"].isdigit()); S["traffic"].update(month_rx_bytes=int(p["value"]), month_tx_bytes=0); return {}
    if a.startswith("apn."):
        c = APN.get(p.get("slot_id")); need(c, "slot")
        ids = [x["profileId"] for x in c["list"]]
        if a == "apn.set_mode": need(p.get("mode") in (0, 1)); c["mode"] = p["mode"]
        elif a == "apn.enable": need(p.get("profile_id") in ids); c["on"] = p["profile_id"]
        elif a == "apn.modify":
            need(p.get("profile_id") in ids and p.get("name") and p.get("apn"))
            for x in c["list"]:
                if x["profileId"] == p["profile_id"]: x.update(profilename=p["name"], wanapn=p["apn"])
        elif a == "apn.add":
            need(p["slot_id"] == 1 and p.get("name") and p.get("apn")); c["list"].append({"profileId": "p%d" % (len(ids) + 1), "profilename": p["name"], "wanapn": p["apn"]})
        else: need(False)
        return {}
    if a == "wireless.config":
        if "channel" in p:
            need(p.get("band") in R and p["channel"] in CH[p["band"]]); R[p["band"]]["channel"] = str(p["channel"]); reload_wifi(); return {"changed": True}
        return {"country": "CN", "radios": {b: {"channel": R[b]["channel"], "supported_channels": CH[b], "enabled": True} for b in R}}
    if a == "wifi.bandwidth.set":
        need(p.get("band") in R and p.get("width") in ([20, 40] if p["band"] == "2g" else [20, 40, 80, 160])); R[p["band"]]["width"] = p["width"]; reload_wifi(); return {"changed": True}
    if a == "wifi.txpower.status": return {b: {"enabled": True, "percent": R[b]["pct"], "txpower_dbm": 19, "limit_dbm": 19} for b in R}
    if a == "wifi.txpower.apply":
        need(p.get("band") in R and p.get("percent") in range(10, 101, 10)); R[p["band"]]["pct"] = p["percent"]; reload_wifi(); return {"changed": True}
    if a.startswith("battery.charge_protection."):
        if a.endswith("set"): need(isinstance(p.get("disabled"), bool)); CP["off"] = p["disabled"]; CP["hold"] = CP["hold"] and not CP["off"]
        if a.endswith("release"): CP["hold"] = False
        S["battery"]["charge_protection"] = {"active": CP["hold"], "mode": 2 if CP["hold"] else 1}
        return {"supported": True, "active": CP["hold"], "mode": 1, "disabled": CP["off"], "threshold_minutes": 960, "default_threshold_minutes": 960}
    if a == "schedule.reboot.set":
        need(set(p) == {"enabled", "time"} and isinstance(p["enabled"], bool) and re.fullmatch(r"([01]\d|2[0-3]):[0-5]\d", p["time"]))
        need(not (p["enabled"] and S["reboot_schedule"]["oem_conflict"]), "oem_schedule_enabled")
        S["reboot_schedule"].update(enabled=p["enabled"], time=p["time"]); return S["reboot_schedule"]
    if a == "cell.lock_nr":
        need(all(isinstance(p.get(k), str) and p[k].isdigit() for k in ("pci", "arfcn", "band"))); S["net"]["lock_nr_cell"] = f"{p['pci']},{p['arfcn']},{p['band']}"; return {}
    if a == "cell.lock_lte":
        need(all(isinstance(p.get(k), str) and p[k].isdigit() for k in ("pci", "earfcn"))); S["net"]["lock_lte_cell"] = f"{p['pci']},{p['earfcn']}"; return {}
    if a == "cell.unlock_all": S["net"].update(lock_nr_cell="0,0,0", lock_lte_cell="0,0"); return {}
    if a == "nat.status": return {"running": False, "wan_ipv4": ["100.64.1.2"], "last": NAT["last"]}
    if a == "nat.detect":
        time.sleep(1.2); NAT["last"] = {"type": "full_cone", "nat_level": 1, "carrier_nat": True, "device": {"type": "port_restricted_cone", "nat_level": 3, "filtering": "address_and_port_dependent"}}
        return NAT["last"]
    if a == "speedtest.start":
        need(set(p) == {"bytes", "threads", "runs"} and 1 << 20 <= p["bytes"] <= 50 << 20 and 1 <= p["threads"] <= 5 and p["runs"] in (1, 3))
        S["speedtest"].update(state="running", received_bytes=0, elapsed_ms=0, average_mbps=None); threading.Thread(target=speed, daemon=True).start(); return {}
    if a == "speedtest.stop": S["speedtest"]["state"] = "cancelled"; return {}
    return {}


SIM = {"5G": "0", "4G1": "0", "4G2": "1"}          # as the vendor says it: 0 tray, 1 built in
OPER = {("5G", "0"): ("China Unicom", "46001"), ("5G", "1"): ("China Mobile", "46000"), ("4G1", "0"): ("CHN-CT", "46011"), ("4G1", "1"): ("China Unicom", "46001"), ("4G2", "0"): ("", ""), ("4G2", "1"): ("China Mobile Com", "46000")}
def sim_switch(k, v):
    if v not in (0, 1): raise KeyError("slot")
    if T.get("simfail"): raise KeyError("simfail")
    if T.get("simstuck"): return {}
    SIM[k] = str(v)
    for m in S["modems"]:
        if m["id"] == k: m["net"].update(operator=OPER[k, str(v)][0], plmn=OPER[k, str(v)][1]); m["sim"]["imsi"] = OPER[k, str(v)][1] and OPER[k, str(v)][1] + "0000000001"; m["sim"]["state"] = "modem_sim_undetected" if k == "4G2" and v == 0 else "modem_init_complete"
    return {}
def ubus(b):
    s, m, g = b.get("service"), b.get("method"), b.get("args") or {}
    if s == "zwrt_zte_mdm.api":
        if m == "sim_switch_slot": return sim_switch("5G", g["slot"])
        if m == "sub_modem_switch_slot": return sim_switch({1: "4G1", 0: "4G2"}[g["sub_modem_num"]], g["sub_modem_slot"])
        e = T.get("simempty")
        return {"get_sim_info": {"st_slot": SIM["5G"], "current_sim_slot": str(int(SIM["5G"]) + 1), "sim_iccid": "898600000000"}, "get_v3t_sim_info": {"v3t_1_st_slot": "" if e else SIM["4G2"], "v3t_2_st_slot": "" if e else SIM["4G1"]}}[m]
    if s == "uci" and m == "get": return {"values": W[g["section"]]}
    if s == "zwrt_apn_object":
        c = APN[g["slotId"]]
        return {"get_apn_mode": {"apn_mode": c["mode"]}, "getAutoApnList": {"apnListArray": [{"profileId": "auto", "wanapn": c["auto"]}]},
                "getManuApnList": {"apnListArray": c["list"]}, "get_enabled_manu_apn_id": {"profileId": c["on"]}}[m]
    return {}


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def reply(self, code, obj):
        b = json.dumps(obj).encode()
        self.send_response(code); self.send_header("content-type", "application/json"); self.send_header("content-length", str(len(b))); self.end_headers(); self.wfile.write(b)
        self.close_connection = True
    def do_GET(self):
        if self.path.startswith("/test/"):
            t = json.loads(urllib.parse.unquote(self.path[6:]))
            with L:
                for k, v in t.pop("state", {}).items(): S[k].update(v) if isinstance(v, dict) and isinstance(S.get(k), dict) else S.__setitem__(k, v)
                for k, v in t.pop("wifi", {}).items(): W[k].update(v)
                if "rsrp" in t: S["modems"][0]["net"]["nr_rsrp"] = t.pop("rsrp")
                if "mod" in t: S["modems"][0]["net"]["nr_rsrp"] = t.pop("mod")
                for i, (rx, tx) in enumerate(t.pop("speed", [])): S["modems"][i]["traffic"].update(rx_speed=rx, tx_speed=tx)
                T.update(t)
            return self.reply(200, {"wifi": W, "guest": G, "apn": APN, "state": {k: S[k] for k in ("clients", "traffic", "sms", "net", "modems") if k in S}})
        if self.path == "/state":
            with L: return self.reply(200, S)
        if self.path in ("/network/recovery", "/traffic/history"):
            if self.headers.get("authorization") != "Bearer " + TOKEN: return self.reply(401, {})
            return self.reply(200, REC if "recovery" in self.path else {"days": HIST, "max_days": 400})
        if self.path == "/events":
            self.send_response(200); self.send_header("content-type", "text/event-stream"); self.end_headers()
            try:
                while True:
                    with L:
                        S["ts"] = int(time.time() * 1000); d = json.dumps(S).encode()
                    self.wfile.write(b"event: state\ndata: " + d + b"\n\n"); self.wfile.flush(); time.sleep(.4)
            except OSError: return
        self.reply(404, {"error": "not found"})
    def do_POST(self):
        b = json.loads(self.rfile.read(int(self.headers.get("content-length", 0))) or b"{}")
        with open(LOG, "a") as f: f.write(json.dumps([self.path, b], ensure_ascii=False) + "\n")
        if self.path == "/ubus/call":
            try:
                with L: return self.reply(200, {"ok": True, "result": ubus(b)})
            except KeyError: return self.reply(502, {"ok": False, "error": {"code": "device_call_failed", "message": "x"}})
        if self.path == "/network/recovery":
            if self.headers.get("authorization") != "Bearer " + TOKEN: return self.reply(401, {})
            if not (set(b) <= set(REC["config"]) and b.get("interval_seconds") in (30, 60, 120) and 3 <= b["failure_threshold"] <= 10): return self.reply(400, {"error": "invalid_recovery_config"})
            REC["config"].update(b); REC["status"] = "waiting" if b["enabled"] else "disabled"
            return self.reply(200, REC)
        if self.path != "/control": return self.reply(404, {"error": "not found"})
        a = b.get("action", "")
        if T["delay"]: time.sleep(T["delay"])
        if T["fail"] == a: return self.reply(409, {"ok": False, "action": a, "error": {"code": T["code"], "message": T["code"]}})
        try:
            with L: r = control(a, b.get("params") or {})
        except (Bad, KeyError) as e:
            return self.reply(400, {"ok": False, "action": a, "error": {"code": "invalid_parameter", "message": str(e)}})
        self.reply(200, {"ok": True, "action": a, "result": r})


http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
