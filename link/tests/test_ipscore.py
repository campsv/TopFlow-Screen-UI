"""可信分：屏幕和 App 用的 C（ipscore.h）和网页后台用的 JS（page-check.js lookIp）对 3000 组随机答案要算出一样的分。要 cc 和 node。"""
import json, os, random, re, subprocess, sys, tempfile
R = os.path.abspath(__file__ + '/../../..'); T = tempfile.mkdtemp(); rnd = random.Random(7); b = lambda p=.3: rnd.random() < p
def one():
    a = None if b(.15) else {'ip': '1.2.3.4', 'is_mobile': b(), 'is_datacenter': b(), 'is_vpn': b(), 'is_proxy': b(), 'is_tor': b(.1), 'is_abuser': b(), 'is_crawler': rnd.choice([False, False, 'GoogleBot', True]), 'company': {'abuser_score': rnd.choice(['0.0039 (Low)', '0.21 (High)', '0 (Very Low)', '0.0333 (Elevated)'])}, 'location': {'country_code': rnd.choice(['JP', 'US'])}}
    q = None if b(.15) else {'status': 'success', 'mobile': b(), 'proxy': b(), 'hosting': b(), 'countryCode': rnd.choice(['JP', 'US'])}
    p = None if b(.2) else {k: v for k, v in {'type': rnd.choice(['Wireless', 'Residential', 'Hosting', 'VPN', 'TOR', 'Business']), 'proxy': rnd.choice(['yes', 'no']), 'vpn': rnd.choice(['yes', 'no', None]), 'risk': rnd.choice([0, 33, 66, 100, '66'])}.items() if v is not None}
    return [a, q, p]
C = [one() for _ in range(3000)]; json.dump(C, open(T + '/c.json', 'w'))
s = open(R + '/admin/www/page-check.js').read(); s = s[s.index('const yes = v'):s.index('const place = ')]
open(T + '/t.js', 'w').write("const fs=require('fs'),CK={geo:{}},ccName=x=>x;let CUR;const webJ=async(w,u)=>{const [a,b,p]=CUR,r=u.includes('ipapi.is')?a:u.includes('ip-api.com')?b:u.includes('proxycheck')?p&&{'1.2.3.4':p}:null;if(!r)throw 0;return r};" + s + ";(async()=>{const o=[];for(CUR of JSON.parse(fs.readFileSync(process.argv[2]))){CK.geo={};const g=await lookIp('1.2.3.4');o.push([g.score,g.word])}console.log(JSON.stringify(o))})()")
open(T + '/t.c', 'w').write('#include <stdio.h>\n#include "ipscore.h"\nint main(int c,char**v){static char b[4000000];FILE*f=fopen(v[1],"r");fread(b,1,sizeof b-1,f);cJSON*l=cJSON_Parse(b),*x;cJSON_ArrayForEach(x,l){cJSON*q[3];for(int i=0;i<3;i++){q[i]=cJSON_GetArrayItem(x,i);if(cJSON_IsNull(q[i]))q[i]=NULL;}ipscore_t s=ip_score(q[0],q[1],q[2]);printf("%d %s\\n",s.score,ip_word(s.score));}return 0;}')
subprocess.run(['cc', '-w', '-I', R + '/link/src', '-I', R + '/link/third_party/cjson', T + '/t.c', R + '/link/third_party/cjson/cJSON.c', '-lm', '-o', T + '/t'], check=True)
js = json.loads(subprocess.run(['node', T + '/t.js', T + '/c.json'], capture_output=True, text=True, check=True).stdout); c = [l.split(' ', 1) for l in subprocess.run([T + '/t', T + '/c.json'], capture_output=True, text=True, check=True).stdout.splitlines()]
d = [(C[i], js[i], c[i]) for i in range(len(C)) if str(js[i][0]) != c[i][0] or js[i][1] != c[i][1]]
print('失败' if d or len(c) != len(C) else '通过', len(C), '组一样' if not d else d[:3], '分数从', min(x[0] for x in js), '至', max(x[0] for x in js)); sys.exit(bool(d))
