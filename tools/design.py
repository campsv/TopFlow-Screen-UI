#!/usr/bin/env python3
"""把屏幕程序导出的页面转成设计画布的画板（.dc.html），样式写在元素上，文字可以直接改。
用法：design.py 导出目录 记号色样式表（make_ui.py 的第三个参数）输出目录
需要 qrt（二维码生成程序），可用 QRT 环境变量指定路径。"""
import json, os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import icons
from palette import THEMES, SIG, DATA, ROLES
from playwright.sync_api import sync_playwright
QRT = os.environ.get('QRT', 'qrt')
SRC, BASE, OUT = sys.argv[1:4]; os.makedirs(OUT, exist_ok=True)
FONT = "-apple-system, BlinkMacSystemFont, 'PingFang SC', 'Noto Sans SC', 'Helvetica Neue', sans-serif"
# 画板名: (标题, 上一页)
B = {'Home':('首页','Home'),'HomeAlert':('首页 · 有提示','Home'),'HomeLte':('首页 · 没连 5G','Home'),'Locked':('锁屏预览','Home'),'Alerts':('需要留意','HomeAlert'),
 'Signal':('网络详情','Home'),'Find':('找信号','Signal'),'Speed':('测速','Signal'),'Nat':('NAT 类型','Signal'),'Cells':('小区锁定','Signal'),'NetMode':('网络模式与频段','Settings'),'Band':('锁频段','NetMode'),
 'Mobile':('移动数据与漫游','Settings'),'Sim':('SIM 卡','Settings'),'Esim':('eSIM','Settings'),'EsimOne':('eSIM 详情','Esim'),'EsimRun':('eSIM · 正在切换','Esim'),'EsimNew':('eSIM · 确认安装','Esim'),'InputCode':('键盘 · 激活码','Esim'),'Apn':('APN','Mobile'),'Link':('聚合与散热','Settings'),
 'Devices':('设备','Home'),'Device':('设备详情','Devices'),'Remark':('改备注','Device'),'InputPinyin':('键盘 · 拼音','Remark'),
 'Wifi':('连 WiFi','Home'),'Guest':('访客 WiFi','Wifi'),'Radio':('信道、带宽和功率','Wifi'),'InputText':('键盘 · 英文','Wifi'),
 'Sms':('短信','Home'),'SmsOpen':('短信内容','Sms'),'Ask':('查流量和话费','Sms'),
 'Usage':('流量','Settings'),'Plan':('套餐与提醒','Usage'),'InputNumber':('键盘 · 数字','Plan'),'Day':('清零日','Plan'),'History':('每日流量','Usage'),
 'Settings':('设置','Home'),'Screen':('屏幕','Settings'),'Power':('省电与供电','Settings'),'Auto':('自动维护','Settings'),'Time':('重启时间','Auto'),'About':('关于本机','Settings'),
 'Control':('快捷开关 · 首页下拉','Home'),'Menu':('重启与关机','Settings'),'Pin':('锁屏密码','Screen')}
SUB = {'signal':'Signal','find':'Find','speed':'Speed','nat':'Nat','cells':'Cells','lock':'NetMode','mobile':'Mobile','sim':'Sim','esim':'Esim','esimone':'EsimOne','apn':'Apn','link':'Link','devices':'Devices','device':'Device','remark':'Remark','wifi':'Wifi','guest':'Guest','radio':'Radio',
 'sms':'Sms','ask':'Ask','usage':'Usage','plan':'Plan','day':'Day','history':'History','settings':'Settings','screen':'Screen','power':'Power','auto':'Auto','time':'Time','about':'About','alerts':'Alerts','control':'Control'}
def target(a, me):
    up = B[me][1]
    if a.startswith('sub:'): return SUB.get(a[4:-5])
    for k, v in {'back':up,'backfunc':up,'x:cancel':up,'menu':'Menu','close':'Settings','smsclose':'Sms','smsask':'Ask','mapply':'NetMode','locktoggle':'Pin'}.items():
        if a == k: return v
    if a == 'x:ok': return None if me == 'InputPinyin' else 'EsimNew' if me == 'InputCode' else up
    for k, v in {'x:esim:':'EsimOne','x:es:add':'InputCode','x:es:on':'EsimRun','x:es:yes':'Esim','x:es:no':'Esim','x:es:cancel':'Esim','openmodal:':'Band','sms:':'SmsOpen','x:dev:':'Device','x:edit:name':'InputPinyin','x:edit:quota':'InputNumber','x:edit:used':'InputNumber','x:edit:':'InputText','x:day:':'Plan','x:preset:':'Device'}.items():
        if a.startswith(k): return v
def qr(text, w, h):
    rows = subprocess.run([QRT], input=text + '\n', capture_output=True, text=True).stdout.split()[1:]
    n = len(rows); s = w // (n + 8); o = (w - s * n) // 2; d = ''
    for r, row in enumerate(rows):
        for m in re.finditer('1+', row): d += f'M{o+m.start()*s} {o+r*s}h{len(m[0])*s}v{s}h-{len(m[0])*s}z'
    return f'<svg role="img" aria-label="WiFi 二维码" width="{w}" height="{h}" viewBox="0 0 {w} {h}" shape-rendering="crispEdges" style="display: block"><path d="{d}" fill="#10142a"></path></svg>'
import itertools
NO = itertools.count(1)
def line(v, lo, hi, w, h, color, area):
    """平滑曲线，画法和设备上一样：斜率受限，不会冲过实际数值；填充从上往下变淡"""
    gid = f'tf-fade-{next(NO)}'   # 每块画板一个编号，放在同一张画布上也不会串色
    n = len(v); st = w / (n - 1); Y = [h - 1 - (x - lo) * (h - 2) / (hi - lo) for x in v]; d = [Y[i+1] - Y[i] for i in range(n - 1)]
    m = [d[0]] + [2 * d[i-1] * d[i] / (d[i-1] + d[i]) if d[i-1] * d[i] > 0 else 0 for i in range(1, n - 1)] + [d[-1]]
    p = f'M0 {Y[0]:.1f}' + ''.join(f'C{(i+1/3)*st:.1f} {Y[i]+m[i]/3:.1f} {(i+2/3)*st:.1f} {Y[i+1]-m[i+1]/3:.1f} {(i+1)*st:.1f} {Y[i+1]:.1f}' for i in range(n - 1))
    return (f'<defs><linearGradient id="{gid}" x1="0" y1="0" x2="0" y2="{h}" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="{color}" stop-opacity="{area}"></stop><stop offset="1" stop-color="{color}" stop-opacity="0"></stop></linearGradient></defs><path fill="url(#{gid})" d="{p}V{h}H0Z"></path>' if area else '') + f'<path fill="none" stroke="{color}" stroke-width="2" stroke-linejoin="round" d="{p}"></path>'
def svg(label, w, h, body, style='display: block'): return f'<svg role="img" aria-label="{label}" width="{w}" height="{h}" viewBox="0 0 {w} {h}" style="{style}">{body}</svg>'
F = [-74,-74,-96,-94,-95,-91,-92,-89,-86,-88,-84,-81,-83,-80,-82,-85,-84,-86]
def hist(w, h): return svg('最近的信号强度曲线', w, h, line(F, min(F) - 4, max(F) + 4, w, h, '{{info}}', .34))
import math
RX = [465 * (.82 + .14 * math.cos((47 - i) / 4.4) + .04 * math.cos((47 - i) / 1.7)) for i in range(48)]; TX = [48 * (1.2 - .2 * math.cos((47 - i) / 3.3)) for i in range(48)]   # 最后一点就是上面写的数
def net(w, h): return svg('最近的下载和上传速度', w, h, line(RX, 0, max(RX) * 1.125, w, h, '{{info}}', .34) + line(TX, 0, max(RX) * 1.125, w, h, DATA, 0))
bars = [(1 + (i * 37 % 11)) for i in range(30, -1, -1)]
def days(w, h):
    bw = w // 31; o = ''
    for i, v in enumerate(bars):
        t = max(2, round(v * (h - 2) / max(bars))); last = i == 30
        o += f'<rect x="{w-(31-i)*bw}" y="{h-t}" width="{bw-2}" height="{t}" rx="{3 if t > 6 else 1}" fill="{DATA if last else "{{info}}"}"' + ('' if last else ' fill-opacity="0.75"') + '></rect>'
    return svg('最近 31 天每天的流量', w, h, o)
def ring(w, h, pct):
    r = w / 2 - 5; c = 2 * math.pi * r; p = min(pct, 100) / 100
    col = '{{bad}}' if pct >= 90 else DATA
    return f'<svg aria-hidden="true" width="{w}" height="{h}" viewBox="0 0 {w} {h}" fill="none" stroke-width="8" style="position: absolute; left: 0; top: 0"><circle cx="{w/2:g}" cy="{h/2:g}" r="{r:g}" stroke="{{{{card2}}}}"></circle><circle cx="{w/2:g}" cy="{h/2:g}" r="{r:g}" stroke="{col}" stroke-linecap="round" stroke-dasharray="{c*p:.1f} {c:.1f}" transform="rotate(-90 {w/2:g} {h/2:g})"></circle></svg><span style="position: relative">{pct}%</span>'
def cc(k, on):
    c = '{{ai}}' if on else '{{txt}}'
    p = {'wifi':'<path d="M3 9.5a13 13 0 0 1 18 0M6.3 13.2a8.3 8.3 0 0 1 11.4 0"></path><circle cx="12" cy="17.5" r="1.6" fill="%s" stroke="none"></circle>','nfc':'<path d="M8 15.5a5 5 0 0 0 0-7M12 18a8.5 8.5 0 0 0 0-12M16 20.5a12 12 0 0 0 0-17"></path>','dps':'<path d="M13.5 3 6.5 13.5h4.6L10 21l7.5-11h-4.7z" fill="%s" stroke="none"></path>',
     'agg':'<path d="M3 5.5 10 12h11M3 18.5 10 12M3 12h7"></path>','fan':'<circle cx="12" cy="7" r="3.4" fill="%s" stroke="none"></circle><circle cx="7.6" cy="14.6" r="3.4" fill="%s" stroke="none"></circle><circle cx="16.4" cy="14.6" r="3.4" fill="%s" stroke="none"></circle>','liq':'<path d="M12 3.5s6 6.6 6 10.8a6 6 0 0 1-12 0C6 10.100 12 3.500 12 3.500z" fill="%s" stroke="none"></path>'}[k].replace('%s', c)
    return f'<svg aria-hidden="true" width="26" height="26" viewBox="0 0 24 24" fill="none" stroke="{c}" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" style="display: block; margin: 0 auto">{p}</svg>'
def bar(mail, pct=86, gen='5G SA', op='中国移动', q=None):
    m = f'<span role="img" aria-label="有未读短信" style="display: flex">{icons.svg("mail", 14)}</span>' if mail else ''
    lit = 2 if gen == '4G' else 4; ink = SIG[q][2] if q is not None else '{{txt}}'; quiet = ink if q is not None else '{{dim}}'; bg = f'; background: {SIG[q][0]}' if q is not None else ''
    bars = ''.join(f'<rect x="{i*4}" y="{round(12-4-2.5*i,1)}" width="3" height="{round(4+2.5*i,1)}" rx="0.6" fill-opacity="{1 if i < lit else .3}"></rect>' for i in range(4))
    return f"""<div style="position: absolute; left: 0; top: 0; width: 320px; height: {28 if q is not None else 26}px; box-sizing: border-box; display: flex; align-items: center; justify-content: space-between; padding: 0 12px{' 2px' if q is not None else ''}; font-size: 13px; line-height: 18px; font-weight: 700; color: {ink}{bg}"><div style="display: flex; align-items: center; gap: 7px"><span>{op}</span><span style="height: 14px; line-height: 14px; padding: 0 4px; border: 1px solid {quiet}; border-radius: 5px; font-size: 11px">{gen}</span>{m}</div><div style="display: flex; align-items: center; gap: 8px"><svg role="img" aria-label="信号 {lit} 格" width="15" height="12" viewBox="0 0 15 12" fill="currentColor">{bars}</svg><span style="display: flex; align-items: center; gap: 4px"><svg aria-hidden="true" width="23" height="11" viewBox="0 0 23 11" fill="none"><rect x="0.65" y="0.65" width="18.7" height="9.7" rx="3" stroke="currentColor" stroke-width="1.3"></rect><rect x="2.5" y="2.5" width="{round(15*pct/100,1)}" height="6" rx="1" fill="currentColor"></rect><rect x="20.5" y="3.5" width="1.5" height="4" rx="0.7" fill="currentColor"></rect></svg>{pct}%</span><span>14:05</span></div></div>"""
EXTRA = f'''body{{font-family:{FONT}}} *{{box-sizing:content-box}}
.seg{{display:flex!important;box-sizing:border-box}} .segc{{display:block!important;flex:1;width:auto!important;text-align:center}}
.row{{display:flex!important;justify-content:space-between;align-items:center}} .lab{{display:block!important;flex:1;width:auto!important}} .ctrl{{display:block!important;width:auto!important}}
.sw{{box-sizing:border-box}} .mst,.mb{{float:right}}
.ccc{{display:flex!important;align-items:center;justify-content:center;margin-left:auto;margin-right:auto}}
.grid2,.grid2 tbody{{display:block}} .grid2 tr{{display:flex}} .grid2 td{{display:block;flex:1;width:auto}}
.mbtn2,.bchip,.bchip-on{{vertical-align:top}} .pring{{position:relative}}'''
JS = r'''([links,svgs,ics,roles])=>{
const INH={'color':1,'font-size':1,'line-height':1,'font-weight':1,'text-align':1,'white-space':1,'font-style':1};
const esc=t=>t.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');
const J=v=>v.replace(/rgb\(1, 0, (\d+)\)/g,(m,n)=>'{{'+roles[n-1]+'}}').replace(/rgba\(1, 0, 99, /g,'rgba({{wv}},').replace(/rgb\((\d+), (\d+), (\d+)\)/g,(m,a,b,c)=>'#'+[a,b,c].map(x=>(+x).toString(16).padStart(2,'0')).join('')).replace(/rgba\((\d+), (\d+), (\d+), ([\d.]+)\)/g,'rgba($1,$2,$3,$4)');
function css(el,par,inA,root){const c=getComputedStyle(el),m=el.computedStyleMap(),p=par?getComputedStyle(par):null,s=[];const get=k=>{try{return m.get(k).toString()}catch(e){return ''}};
 const inter=el.tagName==='A';
 let d=c.display; if(d==='table'||d==='table-cell')d='block';
 const blockish=!['SPAN','B','I','U','A'].includes(el.tagName)&&!(inA&&el.tagName==='DIV');
 if(d==='flex'||d==='inline-block')s.push('display: '+d); else if(d==='block'&&!blockish)s.push('display: block');
 if(c.position==='absolute'||c.position==='relative'){s.push('position: '+c.position);for(const k of ['left','right','top','bottom']){const v=get(k);if(v&&v!=='auto')s.push(k+': '+v)}}
 if(c.float!=='none'){s.push('float: '+c.float)} if(c.clear!=='none')s.push('clear: '+c.clear);
 for(const k of ['width','height','min-height']){const v=get(k);if(v&&v!=='auto'&&v!=='0px'&&d!=='inline')s.push(k+': '+v)}
 if(d==='flex'){if(c.justifyContent!=='normal')s.push('justify-content: '+c.justifyContent);if(c.alignItems!=='normal')s.push('align-items: '+c.alignItems)}
 if(c.flexGrow!=='0')s.push('flex: 1','min-width: 0');
 if(c.boxSizing==='border-box'&&!inter)s.push('box-sizing: border-box');
 for(const k of ['margin','padding']){const v=['top','right','bottom','left'].map(x=>get(k+'-'+x)||'0px');const a=v.map(x=>x==='0px'?'0':x);if(a.some(x=>x!=='0'))s.push(k+': '+(a[0]===a[1]&&a[1]===a[2]&&a[2]===a[3]?a[0]:a[0]===a[2]&&a[1]===a[3]?a[0]+' '+a[1]:a.join(' ')));else if(inter&&!links[el.getAttribute('href')]&&k==='padding')s.push('padding: 0')}
 const bs=['top','right','bottom','left'].map(x=>c['border-'+x+'-width']==='0px'||c['border-'+x+'-style']==='none'?'':c['border-'+x+'-width']+' solid '+J(c['border-'+x+'-color']));
 if(bs.every(x=>x&&x===bs[0]))s.push('border: '+bs[0]);else{if(inter&&!links[el.getAttribute('href')])s.push('border: 0');['top','right','bottom','left'].forEach((x,i)=>{if(bs[i])s.push('border-'+x+': '+bs[i])})}
 if(c.borderTopLeftRadius!=='0px')s.push('border-radius: '+c.borderTopLeftRadius);
 if(c.backgroundImage.startsWith('linear-gradient'))s.push('background: '+J(c.backgroundImage));else if(c.backgroundColor!=='rgba(0, 0, 0, 0)')s.push('background: '+J(c.backgroundColor));else if(inter&&!links[el.getAttribute('href')])s.push('background: none');
 if(c.overflowX==='hidden'&&!root)s.push('overflow: hidden');
 if(c.verticalAlign!=='baseline'&&d.startsWith('inline'))s.push('vertical-align: '+c.verticalAlign);
 for(const k in INH){if(!p||(inter&&!links[el.getAttribute('href')]&&(k==='font-weight'||k==='font-size'||k==='line-height'))||c[k]!==p[k]||(inter&&k==='color')||(inter&&!links[el.getAttribute('href')]&&k==='text-align'))s.push(k+': '+J(c[k]))}
 if(c.textDecorationLine==='underline')s.push('text-decoration: underline','text-underline-offset: 3px');
 if(inter&&!links[el.getAttribute('href')]){s.push('font-family: inherit');if(c.display==='block'&&get('width')==='auto'&&c.position!=='absolute'&&c.float==='none'){const w=el.getBoundingClientRect().width;const bx=['padding-left','padding-right','border-left-width','border-right-width'].reduce((a,k)=>a+parseFloat(c[k]),0);s.push('width: '+Math.round((c.boxSizing==='border-box'?w:w-bx)*100)/100+'px')}s.push('box-sizing: '+c.boxSizing)}
 if(inter&&links[el.getAttribute('href')]&&c.boxSizing==='border-box')s.push('box-sizing: border-box');
 return s.join('; ')}
function ser(el,par,inA){if(getComputedStyle(el).display==='none')return '';
 if(el.classList.contains('sbar'))return '<div style="height: 26px"></div>';
 const key=el.id&&svgs[el.id]!==undefined?el.id:null;const t=el.tagName;let tag,at='';const href=el.getAttribute('href');
 if(t==='A'){if(links[href]){tag='a';at=` href="${links[href]}"`;if(/^[\uE000-\uE0FF\s]*$/.test(el.textContent))at+=' aria-label="返回"'}else{tag='button';at=' type="button"';const sw=el.querySelector('.sw');const dt=el.querySelector('.dot2');if(dt)at+=` role="radio" aria-checked="${dt.classList.contains('on')}"`;else if(sw)at+=` role="switch" aria-checked="${sw.classList.contains('on')}"`;else if(/seg-on|\bon\b|armed/.test(el.className)&&/seg|chip|bchip|ccb/.test(el.className))at+=' aria-pressed="true"';else if(el.id==='bright-bar')at+=' aria-label="亮度 78%"';else if(/bchip-on/.test(el.className))at+=' aria-pressed="true"'}}
 else tag=(inA||['SPAN','B','I','U'].includes(t))?'span':'div';
 if(t==='TABLE'||t==='TBODY'||t==='TR'||t==='TD')tag='div';
 let kids='';if(key)kids=svgs[key];else for(const n of el.childNodes){if(n.nodeType===3){const x=n.textContent.replace(/\s+/g,' ');if(x.trim()){const fs=parseFloat(getComputedStyle(el).fontSize);kids+=[...x].map(ch=>{const c=ch.codePointAt(0);if(c<0xE000||c>=0xE000+ics.length)return esc(ch);return ics[c-0xE000].replace(/SIZE/g,fs).replace('SW',fs<=16?1.6:fs<=22?1.45:1.1).replace('VA',(Math.round(-1.4*fs)/10)+'px')}).join('')}}else if(n.nodeType===1)kids+=(n.tagName==='BR'?'<br>':ser(n,el,inA||t==='A'))}
 const st=css(el,par,inA);const bf=getComputedStyle(el,'::before');if(/^"\S/.test(bf.content))kids=`<span style="font-size: ${bf.fontSize}">${bf.content.slice(1,-1)}</span>`+kids;else if(bf.content!=='none'&&bf.content!=='normal'&&parseFloat(bf.width)>0)kids=`<span aria-hidden="true" style="display: inline-block; width: ${bf.width}; height: ${bf.height}; margin-right: ${bf.marginRight}; border-radius: ${bf.borderTopLeftRadius}; background: ${J(bf.backgroundColor)}; vertical-align: middle"></span>`+kids;
 return `<${tag}${at} style="${st}">${kids}</${tag}>`}
const b=document.body;let h=0;for(const e of b.querySelectorAll('*')){const c=getComputedStyle(e);if(c.display==='none'||c.position==='absolute')continue;const r=e.getBoundingClientRect();if(r.height)h=Math.max(h,r.bottom)}
let out='';for(const n of b.children){const x=ser(n,b.classList.contains('mo')?null:b,false);if(x)out+=x.replace(/^/,'  ')+'\n'}
return {out,h:Math.ceil(h),cls:b.className}}'''
T = json.dumps({t['name']: {k: t[k] for k in ROLES + ['wv']} for t in THEMES}, ensure_ascii=False)
def board(name, title, inner, h, theme='夜航'):
    props = json.dumps({'theme': {'editor': 'enum', 'default': theme, 'options': [t['name'] for t in THEMES]}, '$preview': {'width': 320, 'height': h}}, ensure_ascii=False)
    return f"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>{title}</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<style>
body{{margin:0}}
a{{color:inherit;text-decoration:none}}a:hover{{color:inherit}}
button{{cursor:pointer}}
a:focus-visible,button:focus-visible{{outline:2px solid currentColor;outline-offset:-2px}}
</style>
</helmet>
<div style="width: 320px; height: {h}px; position: relative; overflow: hidden; background: {{{{page}}}}; color: {{{{txt}}}}; font-family: {FONT}; font-size: 14px; line-height: 20px">
{inner}</div>
</x-dc>
<script type="text/x-dc" data-dc-script data-props='{props}'>
class Component extends DCLogic {{
  renderVals() {{
    const colors = {T};
    return colors[this.props.theme ?? '{theme}'] ?? colors['{theme}'];
  }}
}}
</script>
</body>
</html>
"""
PILL = f'<div style="position: absolute; left: 101px; top: 426px; width: 118px; height: 40px; border-radius: 20px; background: {{{{card2}}}}; display: flex; align-items: center; justify-content: center; gap: 8px; font-size: 14px; line-height: 20px; font-weight: 700">{icons.svg("lock", 18)}长按解锁</div>'
css = open(BASE).read(); info = {}
with sync_playwright() as p:
    b = p.chromium.launch(); pg = b.new_page(viewport={'width':320,'height':480})
    def conv(name, me=None):
        s = open(f'{SRC}/{name}.html').read().replace('<link rel="stylesheet" href="style.css">', '').replace("<link rel='stylesheet' href='style.css'>", '')
        s = s.replace('</head>', f'<style>{css}\n{EXTRA}</style></head>')
        if name == 'History': s = re.sub(r"((?:<div class='dr'>.*?</div>){12})(?:<div class='dr'>.*?</div>)+", r'\1', s, flags=re.S)
        if name == 'History': s = s.replace('381 MB', '1.2 GB', 1).replace('69.3 GB', '70.1 GB')
        if name == 'Wifi': s = s.replace('已关闭', '已打开', 1)
        if name == 'Auto': s = s.replace('已关闭 · 00:00', '已关闭 · 04:30')
        acts = set(re.findall(r'''href=["'](act:[^"']+)["']''', s)); links = {}
        for a in acts:
            t = target(a[4:], me or name)
            if t and t != (me or name): links[a] = f'Tf{t}.dc.html'
        on = lambda k: re.search(rf'class=["\']ccb on["\'][^>]*>\s*<span class=["\']ccc["\'] id=["\']cc-{k}', s) is not None
        guest = name == 'Guest'
        pg.set_content(s); R = pg.evaluate("()=>Object.fromEntries([...document.querySelectorAll('[id]')].map(e=>{const r=e.getBoundingClientRect();return [e.id,[Math.round(r.width),Math.round(r.height),e.textContent]]}))"); svgs = {}
        if 'pa-qr' in R: svgs['pa-qr'] = qr('WIFI:T:WPA;S:TopFlow-Guest;P:guest12345;;' if guest else 'WIFI:T:WPA;S:TopFlow-5G;P:topflow2026;;', *R['pa-qr'][:2])
        for i, f in (('pa-hist', hist), ('pa-days', days), ('chart-net', net)):
            if i in R: svgs[i] = f(*R[i][:2])
        if 'pa-ring' in R: svgs['pa-ring'] = ring(*R['pa-ring'][:2], int(R['pa-ring'][2].strip('%')))
        ids = re.findall(r'id=["\'](cc-[a-z]+)["\']', s)
        for i in ids: svgs[i] = cc(i[3:] if i[3:] in ('wifi','nfc','dps','agg','fan','liq') else 'dps', on(i[3:]))
        r = pg.evaluate(JS, [links, svgs, [f'<svg aria-hidden="true" width="SIZE" height="SIZE" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="SW" stroke-linecap="round" stroke-linejoin="round" style="display: inline-block; vertical-align: VA">{icons.D[n]}</svg>' for n in icons.NAMES], ROLES]); m = re.search(r'class="hero[^"]* q(\d)', s); r['q'] = int(m[1]) if m else None; return r
    for n, (title, up) in B.items():
        if n == 'Band':
            base = conv('NetMode', n); m = conv(n)
            inner = bar(True) + '\n' + f'<div aria-hidden="true" style="position: absolute; left: 0; top: 0; width: 320px; height: 480px; overflow: hidden">\n{base["out"].replace("<a ", "<span ").replace("</a>", "</span>").replace("<button type=\"button\"", "<span").replace("</button>", "</span>")}</div>\n<div style="position: absolute; left: 0; top: 28px; width: 320px; height: 452px; background: rgba(0,0,0,0.59)"></div>\n' + m['out']
            inner = re.sub(r'<span href="[^"]+"', '<span', inner); h = 480
        else:
            r = conv(n); h = max(480, r['h']); inner = r['out'] + ('' if n == 'Menu' and False else '') 
            mail = n in ('Locked','Signal','Find','Speed','Nat','Cells','NetMode','Link','Devices','Device','Remark','InputPinyin','Wifi','Guest','Radio','InputText','Sms')
            inner = bar(mail, 12 if n in ('HomeAlert','Alerts') else 86, '4G' if n == 'HomeLte' else '5G SA', q=r['q']) + '\n' + inner
            if n == 'Locked': inner += PILL + '\n'
        open(f'{OUT}/Tf{n}.dc.html', 'w').write(board(n, title, inner, h)); info[n] = {'title': title, 'h': h}
    for n, theme, (src, title) in (('HomeMoss', '苔原', ('Home', '苔原 · 信号中')), ('HomeBerry', '莓果', ('Home', '莓果 · 信号差'))):
        r = conv(n, 'Home')
        open(f'{OUT}/Tf{n}.dc.html', 'w').write(board(n, title, bar(False, q=r['q']) + '\n' + r['out'], 480, theme)); info[n] = {'title': title, 'h': 480}
    b.close()
# 关机充电：程序直接画的
ch = '''<div style="position: absolute; left: 0; top: 178px; width: 320px; display: flex; align-items: center; justify-content: center; gap: 12px"><svg role="img" aria-label="电量 64%，正在充电" width="74" height="40" viewBox="0 0 74 40" fill="none"><rect x="1.2" y="2.2" width="63.6" height="35.6" rx="8" stroke="{{txt}}" stroke-width="2.4"></rect><rect x="68" y="13" width="4" height="14" rx="2" fill="{{txt}}"></rect><rect x="6" y="7" width="35" height="26" rx="4" fill="{{ok}}"></rect></svg><span style="font-size: 48px; line-height: 58px; font-weight: 700">64%</span><svg aria-hidden="true" width="18" height="26" viewBox="0 0 18 26" fill="{{warn}}"><path d="M11 0 0 15h7L4 26l13-16h-7Z"></path></svg></div>
<div style="position: absolute; left: 0; top: 256px; width: 320px; text-align: center; font-size: 17px; line-height: 24px; font-weight: 700">正在充电</div>
<div style="position: absolute; left: 0; top: 286px; width: 320px; text-align: center; font-size: 13px; line-height: 18px; color: {{dim}}">输入 9.0 V · 1800 mA</div>
'''
open(f'{OUT}/TfCharge.dc.html', 'w').write(board('Charge', '关机充电', ch, 480)); info['Charge'] = {'title': '关机充电', 'h': 480}
json.dump(info, open(f'{OUT}/../tf_info.json', 'w'), ensure_ascii=False)
print(len(info), '块画板', {k: v['h'] for k, v in info.items() if v['h'] > 480})
