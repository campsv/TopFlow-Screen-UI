"""Drives the simulator: from simctl import Sim."""
import json, os, shutil, subprocess, sys, time, urllib.error, urllib.parse, urllib.request
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


class Sim:
    def __init__(self, run, port=int(os.environ.get("SIM_PORT", 29463)), binary=None, theme=0, state=None):
        shutil.rmtree(run, ignore_errors=True); os.makedirs(run + "/out")
        shutil.copytree(ROOT + "/ui", run + "/ui"); shutil.copy(binary, run + "/zwrt-devui")
        open(run + "/devui.conf", "w").write(f"theme={theme}\nautooff=0\nrefresh_ms=500\n")
        self.run, self.port = run, port
        self.log = run + "/calls.log"
        self.mock = subprocess.Popen([sys.executable, ROOT + "/tests/ui/sim_datad.py", str(port), self.log, state or ROOT + "/tests/ui/sample_state_mu5252.json"])
        for _ in range(60):
            try: self.test({}); break
            except OSError: time.sleep(.1)
        # the eSIM service with a stand-in card; its tests are in link/tests
        link = os.path.dirname(ROOT) + "/link/tests"; self.card_port = port + 2; os.makedirs(run + "/card"); self.sim_card = None
        if os.path.exists(os.path.dirname(os.path.abspath(binary)) + "/linkd"):
            shutil.copy(os.path.dirname(os.path.abspath(binary)) + "/linkd", run + "/topflow-linkd")
            self.sim_card = subprocess.Popen([sys.executable, link + "/sim_card.py", run + "/card", str(self.card_port)])
            for _ in range(60):
                try: self.card(); break
                except OSError: time.sleep(.1)
        open(run + "/auth.token", "w").write("test-token-123\n")
        env = dict(os.environ, ZWRT_DATAD_TOKEN_FILE=run + "/auth.token", DEVUI_FONT=next((f for f in ("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",) if os.path.exists(f)), ROOT + "/ui/fonts/han.otf"), DEVUI_DEVICE="mu5252", SIM_CMD_LOG=run + "/cmd.log", LINK_PORT=str(port + 1), LINK_DATAD=str(port + 2), LINK_QMI_DIR=run + "/card", LINK_CURL=link + "/fake_curl.py", LINK_ADB=link + "/fake_adb.py", LINK_DIR=run + "/card", LINK_QUICK="4", LINK_MWAN3=run + "/mwan3", LINK_HOME=run, LINK_IW=link + "/fake_iw.py", LINK_NETDIR=run + "/net", LINK_SHARE_PORT=str(port + 9), LINK_EXIT_URL=f"http://127.0.0.1:{port + 2}/exit", LINK_SPEED_URL="http://127.0.0.1:29467")
        os.makedirs(run + "/net/wlan0/phy80211")
        open(run + "/mwan3", "w").write(f"#!/bin/sh\nsleep 0.3\ncurl -s --noproxy '*' http://127.0.0.1:{self.card_port}/mwan3\n"); os.chmod(run + "/mwan3", 0o755)
        self.p = subprocess.Popen([run + "/zwrt-devui"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(run + "/err.log", "w"), text=True, env=env, cwd=run)
        time.sleep(1.2)

    def test(self, o): return json.loads(urllib.request.urlopen(f"http://127.0.0.1:{self.port}/test/" + urllib.parse.quote(json.dumps(o)), timeout=5).read())
    def card(self, **k): return json.loads(urllib.request.urlopen(f"http://127.0.0.1:{self.card_port}/test/" + urllib.parse.quote(json.dumps(k)), timeout=5).read())
    def dev(self, **k): return json.loads(urllib.request.urlopen(f"http://127.0.0.1:{self.card_port}/dev/" + urllib.parse.quote(json.dumps(k)), timeout=5).read())
    def link(self, path="/esim", body=None):
        try: return json.loads(urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{self.port + 1}{path}", None if body is None else json.dumps(body).encode()), timeout=9).read())
        except urllib.error.HTTPError as e: return json.loads(e.read())
    def cmd(self, s):
        self.p.stdin.write(s + "\n"); self.p.stdin.flush()
        r = self.p.stdout.readline()
        if not r: raise RuntimeError(f"sim died: {open(self.run + '/err.log').read()[-3000:]}")
        return r.strip()
    def state(self): return json.loads(self.cmd("state"))
    def rect(self, sel):
        r = self.cmd("rect " + sel)
        return None if r == "none" else tuple(map(int, r.split()))
    def unlock(self): self.cmd("hold 160 250 800"); time.sleep(.3)
    def wait(self, f, t=8):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(.05)
        return False
    def shot(self, name):
        p = f"{self.run}/out/{name}"
        self.cmd(f"shot {p}.ppm"); Image.open(p + ".ppm").save(p + ".png"); os.remove(p + ".ppm")
    def html(self, name): self.cmd(f"html {self.run}/out/{name}.html"); self.shot(name)
    def act(self, act, wait=.25):
        """Scroll the link into view like a finger would, then tap its centre."""
        sel = f'a[href="act:{act}"]'
        for _ in range(14):
            r = self.rect(sel)
            if not r: raise RuntimeError(f"no link {act} on {self.state()['page']}")
            x, y, w, h = r; cy = y + h // 2
            if 30 <= cy <= 474: break
            d = max(-260, min(260, 250 - cy))
            self.cmd(f"swipe 300 {250 - d // 2} 300 {250 + d // 2} 260"); time.sleep(.45)
        self.cmd(f"hold {x + w // 2} {cy} 45"); time.sleep(wait)
    def type(self, s):
        for c in s:
            h = f"x:k:{ord(c):02x}"
            if not self.rect(f'a[href="act:{h}"]'):
                if not self.rect('a[href="act:x:layer:1"]') and self.rect('a[href="act:x:layer:0"]'): self.act("x:layer:0", .12)
                if c.isupper(): self.act("x:layer:1", .12)
                elif not (c.isalnum() or c == " "):
                    self.act("x:layer:2", .12)
                    if not self.rect(f'a[href="act:{h}"]'): self.act("x:layer:3", .12)
            self.act(h, .08)
    def calls(self, name=None):
        if not os.path.exists(self.log): return []
        r = [json.loads(l) for l in open(self.log)]
        return [b for p, b in r if p == "/control" and (name is None or b.get("action") == name)]
    def posts(self, path): return [b for p, b in (json.loads(l) for l in open(self.log)) if p == path]
    def close(self):
        try: self.cmd("quit"); self.p.wait(8)
        except Exception: self.p.kill()
        self.mock.kill(); self.mock.wait()
        try: self.link("/quit", {})
        except OSError: pass
        if self.sim_card: self.sim_card.kill(); self.sim_card.wait()
        return self.p.returncode
