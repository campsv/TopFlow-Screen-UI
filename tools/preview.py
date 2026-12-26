#!/usr/bin/env python3
"""在电脑上看界面：把令牌换成示例数据，用 Chromium 按 320x480 渲染。
这不是设备上的 litehtml，只用来检查内容、溢出和层级；片段结构照 zwrt-devui 1.3.12 的 src/htmlmain.c。"""
import json, os, re, sys
from playwright.sync_api import sync_playwright
UI, STATE, OUT = sys.argv[1:4]; os.makedirs(OUT, exist_ok=True)
S=json.load(open(STATE)); css=open(UI+'/style.css').read()
def spd(b):
    v=b*8; 
    for u,d in(('Mbps',1e6),('Kbps',1e3)): 
        if v>=d: x=v/d; return f'{x:.0f} {u}' if x>=10 else f'{x:.1f} {u}'
    return f'{v:.0f} bps' if v>=10 else f'{v:.1f} bps'
def toks(**o):
    th=o.get('theme','dark th-ocean dev-mu5252'); lte=o.get('lte'); locked=o.get('locked')
    mods=''
    demo=[('5G','g5','CMHK','ok','在线','NR','-74','25.0','n78',48,12_400_000,1_900_000),('4G1','g4','csl.','ok','在线','RSRP','-82','22.0','B3',44,1_900_000,310_000),('4G2','g4','CMHK',*(('muted','无卡','RSRP','-','-','-','--',0,0) if o.get('nosim') else ('ok','在线','RSRP','-109','3.0','B7',45,900_000,120_000)))]
    if lte: demo[0]=('5G','g4','CMHK','q-mid','未连接','RSRP','-','-','-',47,0,0)
    for i,op,c,st,lab,rs,sn,bd,t,rx,tx in [(a,d,e,f,g,h,j,k,l,m,n) for a,b,d,e,f,g,h,j,k,l,m,n in demo]:
        cl='g5' if lab=='NR' else 'g4'; v=0 if rs=='-' else int(rs); q='' if not v else 'q-good' if v>=-85 else 'q-mid' if v>=-105 else 'q-bad'
        tt=t if isinstance(t,str) else f'{t}°'
        mods+=f"<div class='mrow'><div class='mh'><span class='chip {cl}'>{i}</span><span class='mo'>{op}</span><span class='mst {c}'>{st}</span></div><div class='mm'><span class='ml'>{lab}</span><b class='{q}'>{rs}</b><span class='ml ml2'>SINR</span><b>{sn}</b><span class='mb'>{bd} · {tt}</span></div><div class='mr'><span class='acc'>↓</span>{spd(rx)} <span class='acc2'>↑</span>{spd(tx)}</div></div>"
    mods=f"<div class='card mdm'><div class='title'>多基带<span class='sub'>3 路</span></div>{mods}</div>"
    seg=lambda n,its,idn='': f"<div {idn} class='seg seg{n}'>"+''.join(f"<a href='#' class='segc{' seg-on' if on else ''}'>{t}</a>" for t,on in its)+'</div>'
    cl=S['clients']['list']
    car="<div class='ccd'><span class='cb'>n78</span><span class='cbw'> 100MHz</span><span class='cinfo'><span class='carfcn'>ARFCN 628704</span><span class='cpci'>PCI 654</span></span><div class='cm'><span class='ml'>RSRP</span><span class='q-good'>-74</span><span class='ml ml2'>SINR</span><span class='q-good'>25.0</span></div></div>"
    t=dict(THEME=th,STATUSBAR="<div class='sbar'></div>",DOTS='' if locked else "<div class='dots'><span class='dot on'></span></div>",GENCLASS='glte' if lte else 'g5',GEN='LTE' if lte else '5G',WAN='已连接',
     RSRP='0' if lte else '-74',RSRQ='0' if lte else '-14',SINR='-' if lte else '25.0',PCI='654',QCI='9',OPER='CMHK',BAND='n78',RXSPEED='122 Mbps',TXSPEED='18 Mbps',MODEMCARDS=mods,
     AGGSUM='3/3 在线',AGGSTATE='在线 · 3/3 条链路',AGGCLASS='on',AGGPATHS=''.join(f"<div class='aggp'><span class='ad {c}'></span><span class='an'>{n}</span><span class='av'>{l} ms<span class='muted'> · 丢包 </span>{p}%</span></div>" for n,l,p,c in(('5G',35,'0.2','on'),('4G2',35,'0.7','on'),('4G1',34,'0.6','off'))),
     FANSTATE='17% · 48°C',LIQSTATE='待机',FANSEG=seg(3,[('原厂',0),('曲线',1),('常开',0)]),LIQSEG=seg(3,[('自动',1),('低档',0),('高档',0)]),
     TEMPS="<table class='grid2'><tr><td class='gl'>CPU <b>46°</b></td><td>5G <b>48°</b></td></tr><tr><td class='gl'>4G1 <b>44°</b></td><td>4G2 <b>45°</b></td></tr></table>",
     CLIENTS='4',CLIENTLIST=''.join(f"<div class='cli'><span class='cn'>{c['name']}</span><span class='cip'>{c['ip']}</span></div>" for c in cl) if not o.get('empty') else "<div class='cli muted'>暂无已连接设备</div>",
     SSID='TOPFLOW-3A7C',KEY='k7Rm2q9X' if o.get('show') else '********',KEYBTN='隐藏密码' if o.get('show') else '显示密码',ENC='WPA2/WPA3',WIFICLASS='on',WIFI24CLASS='on',WIFI5CLASS='on',WIFI24STATE='已开启',WIFI5STATE='已开启',NFCCLASS='off',NFCSTATE='已关闭',DHCP_IP='192.168.0.1',
     SMSLIST="<div class='sms muted'>暂无短信</div>" if o.get('empty') else ''.join(f"<a href='#' class='sms{u}'><div class='smsh'><span class='smsn'>{n}</span><span class='smsd'>{d}</span></div><div class='smsp'>{x}</div></a>" for u,n,d,x in((' un','10086','12-17 14:05','【中国移动】您本月套餐内通用流量已使用 38.6 GB，剩余 61.4 GB…'),('','CMHK','12-16 09:12','Your data roaming service is now active. Dial *#130# to check…'),('','csl','12-01 08:30','您 11 月的账单已出，可登录网站查看。'))),
     SHEETCLASS='',BRIGHT='60',BRIGHTBAR='',MODEL='ZTE TOPFLOW',RXBYTES='12.4 GB',TXBYTES='2.1 GB',SPUNITSTATE='比特率 Mbps',SPUNITCLASS='on',BAT='95',NETSEG=seg(4,[('自动',1),('5G SA',0),('5G NSA',0),('4G',0)]),CURSA='全部频段',CURNSA='全部频段',CURLTE='已锁 B3 B7',
     AUTOOFF=seg(6,[('关',0),('30秒',1),('1分',0),('2分',0),('5分',0),('10分',0)]),AUTOBRIGHTCLASS='off',LOCKCLASS='off',LOCKSTATE='未开启',BATPCTCLASS='on',SBSPEEDCLASS='off',SBSPEEDSTATE='已隐藏',
     PSMCLASS='on',PSMSTATE='已开启（省电）',DPSCLASS='off',PWRLBL='放电',PWR='3.4',BATTEMP='38',BATV='4.34',CHGV='0.03',SWVER='BD_TOPFLOWMU5252V1.0.0B22',IMEI='***************',IMEIBTN='显示',UPTIME='0d 03:12:05',CPUUSAGE='17',CPUTEMP='46',MEMDETAIL='837/1590 MB',
     SIGNALCARDS=f"<div class='card'><div class='title'>CMHK <span class='sub'>ENDC</span><span class='qa'>QCI <b>9</b><br>AMBR <b>4294/4294 Mbps</b></span></div>{car}</div>",NEIGHBORCARDS='',STFUNCTIONTILE="<a href='#' class='func-tile ft-speed'><span class='func-ic'></span><span class='func-go'>&gt;</span><span class='func-name'>网络测速</span><span class='func-desc'>打开完整测速仪表盘</span></a>",
     CCEXTRA="<div class='cc-grid cc2'><a href='#' class='ccb on'><span class='ccc'></span><span class='ccl'>聚合</span></a><a href='#' class='ccb off'><span class='ccc'></span><span class='ccl'>风扇常开</span></a><a href='#' class='ccb off'><span class='ccc'></span><span class='ccl'>液冷</span></a></div>",
     PWROFFLBL='再按一次' if o.get('armed') else '关机',PWROFFCLS='armed' if o.get('armed') else '',PWRREBLBL='重启',PWRREBCLS='',LOCKTITLE='请输入锁屏密码',PINDOTS="<div class='pin-slots'>"+"<span class='ps'><span class='dot'></span></span>"*2+"<span class='ps'><span class='ring'></span></span>"*2+"</div>",LOCKMSG='',LOCKAUX='',TOAST=f"<div class='toast'>{o['toast']}</div>" if o.get('toast') else '')
    return t
def html(f,**o):
    s=open(f'{UI}/{f}').read(); t=toks(**o); miss=set(re.findall(r'\{\{([A-Z0-9_]+)\}\}',s))-set(t)
    if miss: print(f,'示例里没有的令牌',miss)
    s=re.sub(r'\{\{([A-Z0-9_]+)\}\}',lambda m:str(t.get(m[1],'')),s)
    ext='''a{color:-webkit-link}*{font-weight:400!important}body{font-family:"Noto Sans CJK SC","Noto Sans SC","Droid Sans Fallback",sans-serif}'''
    bar=f'<div style="position:absolute;left:0;top:0;width:320px;height:26px;background:#070c15;font-size:14px;line-height:26px;color:#f2f6fa"><span style="margin-left:10px">14:32</span><span style="position:absolute;right:9px">{"LTE" if o.get("lte") else "5G"}　95%</span></div>'
    if 'STATUSBAR' not in open(f'{UI}/{f}').read(): bar=''
    if o.get('locked'): bar+='<div style="position:absolute;left:94px;top:430px;width:132px;height:32px;border-radius:16px;background:rgba(255,255,255,.18);text-align:center;font-size:14px;line-height:32px">长按解锁</div>'
    s=s.replace('<link rel="stylesheet" href="style.css">',f'<style>{ext}\n{css}</style>').replace('</body>',bar+'</body>')
    return s
SH=[('home','00-home.html',{}),('home-lte','00-home.html',{'lte':1}),('home-nosim','00-home.html',{'nosim':1}),('home-locked','00-home.html',{'locked':1}),('home-toast','00-home.html',{'toast':'聚合已开启'}),('home-song','00-home.html',{'theme':'dark th-aurora dev-mu5252'}),('home-zhe','00-home.html',{'theme':'dark th-sunset dev-mu5252'}),('home-mo','00-home.html',{'theme':'dark th-violet dev-mu5252'}),
 ('signal','subpages/signal.html',{}),('devices','subpages/devices.html',{}),('devices-empty','subpages/devices.html',{'empty':1}),('wifi','subpages/wifi.html',{}),('wifi-show','subpages/wifi.html',{'show':1}),('sms','subpages/sms.html',{}),('sms-empty','subpages/sms.html',{'empty':1}),('settings','subpages/settings.html',{}),('lock','subpages/lock.html',{}),('link','subpages/link.html',{}),('usage','subpages/usage.html',{}),('screen','subpages/screen.html',{}),('power','subpages/power.html',{}),('about','subpages/about.html',{}),('control','subpages/control.html',{}),('menu','menu.html',{}),('menu-armed','menu.html',{'armed':1}),('lockscreen','lockscreen.html',{})]
MOD={'modal-band':"<body class='mo'><div class='modal dark th-ocean dev-mu5252'><div class='mtitle'>5G SA 频段</div><div class='mbands'>"+''.join(f"<a class='bchip{'-on' if n in('n1','n78') else ''}'>{n}</a> " for n in('n1','n3','n5','n8','n28','n38','n41','n77','n78','n79'))+"</div><div class='mbtns'><a class='mbtn2'>全选/全不选</a><a class='mbtn2'>反选</a><a class='mbtn2 prim'>应用</a></div></div></body>",
 'modal-sms':"<body class='mo'><div class='modal dark th-ocean dev-mu5252'><div class='mtitle'>10086</div><div class='smsmdate'>12-17 14:05</div><div class='smsmview'><div class='smsmbody'>【中国移动】您本月套餐内通用流量已使用 38.6 GB，剩余 61.4 GB。数据截至 12 月 17 日 14:00。</div></div><div class='mbtns'><a class='mbtn2 prim mfull'>关闭</a></div></div></body>"}
with sync_playwright() as p:
    b=p.chromium.launch(); pg=b.new_page(viewport={'width':320,'height':480},device_scale_factor=1.5)
    for n,f,o in SH:
        pg.set_content(html(f,**o)); h=pg.evaluate('document.documentElement.scrollHeight')
        bad=pg.evaluate('''()=>{const r=[];for(const e of document.querySelectorAll('body *')){const own=[...e.childNodes].some(c=>c.nodeType===3&&c.textContent.trim());if(!own)continue;const g=document.createRange();g.selectNodeContents(e);const q=g.getBoundingClientRect();if(q.width&&(q.right>320.5||q.left<-.5))r.push(e.textContent.trim().slice(0,20)+' '+Math.round(q.right));}
          for(const e of document.querySelectorAll('a')){const q=e.getBoundingClientRect();if(q.width&&q.height<40)r.push('TAP '+Math.round(q.height)+' '+e.textContent.trim().slice(0,12));}return r}''')
        print(n,h,bad)
        pg.screenshot(path=f'{OUT}/{n}.png',full_page=True)
    for n,m in MOD.items():
        pg.set_content(f'<style>a{{color:-webkit-link}}*{{font-weight:400!important}}{css}html{{background:#111a28}}</style>'+m); pg.screenshot(path=f'{OUT}/{n}.png')
    b.close()
