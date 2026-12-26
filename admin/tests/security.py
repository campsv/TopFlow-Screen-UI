"""后台的登录、钥匙和不该打开的地址。security.py 电脑版linkd   (not from 127.0.0.1: that one needs no login)"""
import json, socket, sys, urllib.error, urllib.request
from sim import Sim
s_ = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s_.connect(('192.0.2.1', 9)); H = 'http://%s:29564' % s_.getsockname()[0]; bad = 0
def api(m,path,body=None,tok=None,h={}):
    r=urllib.request.Request(H+path,json.dumps(body).encode() if body is not None else None,method=m,headers={**({'authorization':'Bearer '+tok} if tok else {}),**h})
    try:
        with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(r,timeout=30) as x: return x.status,x.read()
    except urllib.error.HTTPError as e: return e.code,e.read()
def ok(n,c,x=''):
    global bad; bad += not c; print(('通过 ' if c else '失败 ')+n, '' if c else str(x)[:300])
with Sim(sys.argv[1]):
    T='test-token-123'
    a=api('GET','/admin/'); ok('页面不用登录',a[0]==200)
    for p in('/admin/state','/admin/sys','/admin/keys','/admin/prefs','/admin/logs','/admin/pcap','/admin/ips','/admin/core','/admin/update','/dev','/care/backup'): a=api('GET',p); ok('没登录读不到 '+p,a[0]==401,a)
    for p in('/admin/fetch','/admin/control','/admin/ubus','/admin/service','/admin/rescue','/admin/keys','/admin/prefs','/admin/own','/admin/batch','/admin/tool','/admin/pcap','/admin/whois','/admin/dns','/admin/update','/admin/update/package'): a=api('POST',p,{}); ok('没登录改不了 '+p,a[0]==401,a)
    a=api('GET','/admin/state',tok=T); s=json.loads(a[1]); ok('登录后有状态',a[0]==200 and 'net' in s,a[1][:200])
    k=json.loads(api('POST','/admin/keys',{'name':'只读','ro':True},T)[1])['fresh']; f=json.loads(api('POST','/admin/keys',{'name':'全部','ro':False},T)[1])['fresh']
    ok('只读钥匙能读',api('GET','/dev/status',tok=k)[0]==200 and api('GET','/stats?part=summary',tok=k)[0]==200)
    for p,b in(('/dev/redial',{}),('/admin/control',{'action':'x'}),('/lan/line',{}),('/admin/keys',{'name':'x'}),('/admin/update',{'do':'back'}),('/admin/update/package',{}),('/care/pause',{})): a=api('POST',p,b,k); ok('只读钥匙无法 '+p,a[0] in(401,403),a)
    a=api('GET','/care/backup',tok=k); ok('只读钥匙拿不到备份',a[0] in(401,403),a)
    a=api('POST','/care/pause',{'mac':'aa:bb:cc:dd:ee:ff','min':1},f); ok('全部钥匙能改设置',a[0] not in(401,403),a)
    a=api('POST','/admin/keys',{'name':'y'},f); ok('钥匙无法再造钥匙',a[0] in(401,403),a)
    for p,b in(('/admin/update',{'do':'back','to':'7.0'}),('/admin/update/package',{})): a=api('POST',p,b,f); ok('全部钥匙也无法更新 '+p,a[0] in(401,403),a)
    a=api('GET','/dev/status',tok='tf_'+'a'*40); ok('假钥匙不行',a[0]==401,a)
    ks=json.loads(api('GET','/admin/keys',tok=T)[1])['keys']; ok('列表里没有整把钥匙',k not in json.dumps(ks) and f not in json.dumps(ks))
    api('POST','/admin/keys',{'del':0,'made':ks[0]['made']},T); ok('作废后无法用',api('GET','/dev/status',tok=k)[0]==401)
    for u in('file:///etc/passwd','http://127.0.0.1:9090/','http://192.168.0.1/','http://localhost/','gopher://x/','http://[::1]/','http://a.com/ -o x','http://2130706433/','http://0x7f.1/','http://127.1/','http://0177.0.0.1/','http://172.16.0.1/','http://1.2.3.4.5/','http://intranet/'): a=api('POST','/admin/fetch',{'way':0,'url':u},T); ok('无法替人打开 '+u,a[0]>=400,a)
    for q in({'kind':'ping','host':'-f x'},{'kind':'ping','host':'a;id'},{'kind':'x','host':'a.com'}): a=api('POST','/admin/tool',q,T); ok('工具拒绝 '+str(q),a[0]>=400,a)
    a=api('POST','/admin/fetch',{'way':0,'url':'https://1.1.1.1/cdn-cgi/trace'},T); ok('公网地址可以',a[0]==200,a)
    big=api('POST','/admin/prefs',{'x':'a'*70000},T); ok('设置太大不收',big[0]>=400,big)
    c=[api('POST','/admin/login',{'password':'n%d'%i})[0] for i in range(12)]; print('连续输错:',c); a=api('POST','/admin/login',{'password':'web-pass-1'}); print('锁住后用对的密码:',a[0],a[1][:120].decode()); ok('连续输错会锁一会儿',429 in c,c)
print('失败', bad); sys.exit(bool(bad))
