"""The device in play: datad and its login, the cards, linkd with the outside world faked. with Sim(LINKD) as url: ..."""
import os, shutil, subprocess, sys, tempfile, time, urllib.request
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); D, L, C, P = 29563, 29566, 29565, 29564
class Sim:
    def __init__(self, linkd, mihomo=''): self.linkd = os.path.abspath(linkd); self.mihomo = mihomo
    def __enter__(self):
        self.t = t = tempfile.mkdtemp(prefix='tfadmin-'); os.makedirs(t + '/card'); py = sys.executable
        if self.mihomo: shutil.copytree(R + '/pack/topflow_ui/proxy/rules', t + '/proxy/rules'); shutil.copy(self.mihomo, t + '/proxy/mihomo'); os.chmod(t + '/proxy/mihomo', 0o755)
        q = dict(stdout=open(t + '/log', 'w'), stderr=subprocess.STDOUT)
        open(t + '/mwan3', 'w').write(f'#!/bin/sh\nsleep 0.2\ncurl -s --noproxy "*" http://127.0.0.1:{C}/mwan3\n'); os.chmod(t + '/mwan3', 0o755)
        env = dict(os.environ, SIM_ALL_L3=os.environ.get('SIM_ALL_L3') or '1', LINK_LAN_ALL='1', LINK_PORT=str(P), LINK_DATAD=str(C), LINK_DATAD_LAN=str(L), LINK_QMI_DIR=t + '/card', LINK_DIR=t + '/card', LINK_CURL=os.environ.get('SIM_CURL') or R + '/link/tests/fake_curl.py', LINK_QUICK='4', LINK_HOME=t, LINK_MWAN3=t + '/mwan3', LINK_SPEED_URL='http://127.0.0.1:29468', ADMIN_CURL=R + '/admin/tests/fake_web.py', ADMIN_WWW=R + '/admin/www')
        self.p = [subprocess.Popen(c, env=env, **q) for c in ([py, R + '/prog/tests/ui/sim_datad.py', str(D), t + '/calls', R + '/prog/tests/ui/sample_state_mu5252.json'], [py, R + '/admin/tests/sim_lan.py', str(L), str(D)], [py, R + '/link/tests/sim_card.py', t + '/card', str(C)])]
        time.sleep(1.2); self.p.append(subprocess.Popen([self.linkd], env=env, **q)); time.sleep(1.5); return P
    def __exit__(self, *a):
        for p in self.p: p.terminate()
        for p in self.p: p.wait()
        shutil.rmtree(self.t, ignore_errors=True)
