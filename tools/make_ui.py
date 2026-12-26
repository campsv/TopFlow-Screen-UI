#!/usr/bin/env python3
"""生成 TopFlow 屏幕界面（第五版）。颜色都在 palette.py，图标在 icons.py。
zwrt-devui 1.3.12 的原样式（MIT）先换成配色里的颜色名，再加本设计的版式；每套底色输出一份样式表。"""
import re, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from icons import CH
from palette import THEMES, SIG, HUE, FEAT, MARK, fill, admin
SRC=sys.argv[1]; OUT=sys.argv[2]
css=open(SRC).read()
css=re.sub(r'/\* Shared styles.*?\*/','/* TopFlow 屏幕界面。基于 zwrt-devui 的 style.css（MIT）换色改版。\n   litehtml：没有 grid、脚本、动画、图片；图标是字体私用区里的字符。 */',css,flags=re.S)
css=re.sub(r'body\.th-\w+\s*\{[^}]*\}\n?','',css)
css=re.sub(r'\.th-(ocean|aurora|sunset|violet)[^{}]*\{[^}]*\}\n?','',css)
css=re.sub(r'\.sms\.un \.smsn:before[^}]*\}\n?','',css)
css=css.replace('background: url(glass-thin);','').replace('background: url(glass);','')
for a,b in {'#f2f6fa':'@txt','#93a4b8':'@dim','#56677a':'@faint','#c7d2de':'@txt','#4ade80':'@ok','#fbbf24':'@warn','#f87171':'@bad','#0b1220':'@ai','#a78bfa':'@info','#f5f3ff':'@txt','#c4b5fd':'@dim','#070c15':'@page','#101b2b':'@card','#1c2a3d':'@card','#8b5cf6':'@info','#f2e8ff':'@txt'}.items():
    css=re.sub(a+r'\b',b,css,flags=re.I)
css=css.replace('rgba(255,255,255,','rgba(@wv,')
css+=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'layout.css')).read()
for i,(a,b,k) in enumerate(SIG): css+=f'.hero.q{i} {{ background: linear-gradient(180deg, {a}, {b}); color: {k}; }}\n.q{i} .hb span {{ background: {k}; }}\n\n.q{i} .subback {{ color: {k}; }}\n.q{i} .subback .bk {{ background: rgba({int(k[1:3],16)},{int(k[3:5],16)},{int(k[5:],16)},0.14); }}\n.q{i} .hb .un {{ background: rgba({int(k[1:3],16)},{int(k[3:5],16)},{int(k[5:],16)},0.2); }}\n'
for k,v in HUE.items(): css+=f'.h-{k} {{ background: {v}; }}\n'
os.makedirs(OUT+'/subpages',exist_ok=True); os.makedirs(OUT+'/functions',exist_ok=True)
GLASS=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'glass.css')).read()
for i,t in enumerate(THEMES): open(f'{OUT}/style{"-%d" % i if i else ""}.css','w').write(fill(css+GLASS,t))
import shutil; shutil.rmtree(OUT+'/wallpapers',ignore_errors=True); shutil.copytree(os.path.join(os.path.dirname(os.path.abspath(__file__)),'wallpapers'),OUT+'/wallpapers')
shutil.rmtree(OUT+'/logos',ignore_errors=True); shutil.copytree(os.path.join(os.path.dirname(os.path.abspath(__file__)),'logos'),OUT+'/logos')   # 运营商图标（make_logos.py）
A=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../admin/www/app.css'); a=open(A).read()   # 网页后台的颜色
open(A,'w').write(re.sub(r'(/\* 颜色：palette\.py 生成 \*/\n).*?(/\* 颜色完 \*/)',lambda m:m[1]+admin()+m[2],a,flags=re.S))
import admin_logos; admin_logos.write()   # 网页后台也用同一套
if len(sys.argv)>3: open(sys.argv[3],'w').write(fill(css,MARK))   # 给 design.py

def page(path,body,cls=''):
    open(f'{OUT}/{path}','w').write(f'''<!DOCTYPE html>
<html lang="zh-CN">
<head><meta charset="UTF-8"><link rel="stylesheet" href="style.css"></head>
<body class="{{{{THEME}}}}{cls}">
{body}</body>
</html>
''')
def ic(n): return CH[n]
GO=f'<span class="go">{CH["chev"]}</span>'
def head(t,right=''): return f'''  {{{{STATUSBAR}}}}
  <div class="subtop">
    <span class="subr">{right}</span>
    <a href="act:back" class="subback"><span class="bk">{CH["back"]}</span>{t}</a>
  </div>
'''
END='  <div class="pgpad"></div>\n'
BUSY='  {{XBUSY}}\n'
def grp(*a): return '  <div class="grp">\n'+''.join(a)+'  </div>\n'
def rows(*a): return '  <div class="rows">\n'+''.join(a)+'  </div>\n'
def card(x): return '  <div class="card">\n'+x+'  </div>\n'
def group(t): return f'  <div class="group">{t}</div>\n'
def note(t): return f'  <div class="note">{t}</div>\n'
def tic(i,h): return f'<span class="tic h-{h}">{CH[i]}</span>'
def li(t,v,act,icon=None): return f'    <a href="act:{act}" class="li"><span class="liv">{v}{GO}</span>{tic(*FEAT[icon]) if icon else ""}{t}</a>\n'
def ro(t,v): return f'    <div class="li"><span class="liv">{v}</span>{t}</div>\n'
def sw(t,st,act,k): return f'''    <a href="act:{act}" class="row">
      <span class="lab">{t}<span class="st">{st}</span></span>
      <span class="ctrl"><span class="sw {{{{{k}}}}}"><span class="kn"></span></span></span>
    </a>
'''
def lnk(act,t): return f'<a href="act:{act}" class="act">{t}</a>'
def kv(k,v,*act): return f'    <div class="kv">{"".join(act)}<span class="ck">{k}</span><span class="cv">{v}</span></div>\n'
def duo(*a): return '    <div class="duo">'+''.join(f'<span class="dc{" w2" if len(a)==1 else ""}"><span class="ck">{k}</span><span class="cvs">{v}</span></span>' for k,v in a)+'</div>\n'
def btn(act,t,cls=''): return f'  <a href="act:{act}" class="btn{" "+cls if cls else ""}">{t}</a>\n'
def srow(t,v,x,sec=''): return card(f'    <div class="srow"><span class="sval">{v}</span>{t}</div>\n    {x}\n'+(f'    <div class="sec">{sec}</div>\n' if sec else ''))

page('00-home.html',f'''  {{{{STATUSBAR}}}}
  <div class="hcs">{{{{XCARDS}}}}</div>
  <div class="main">
    <a href="act:sub:devices.html" class="net">
      <span class="nk"><span class="nr">聚合 {{{{AGGSUM}}}} · {{{{XCLIENTS}}}} 台设备</span>网速</span>
      <span class="rate"><span class="up"><span class="up1">{ic('up')}</span> {{{{TXSPEED}}}}</span><span class="dn1">{ic('down')}</span> {{{{RXSPEED}}}}</span>
      <span id="chart-net" class="chart"></span>
    </a>
    {{{{XALERT}}}}
  </div>
  {{{{DOTS}}}}
  <div class="nav">
    <a href="act:sub:signal.html" class="n"><span class="ni">{ic('bars')}</span>蜂窝</a>
    <a href="act:sub:devices.html" class="n"><span class="ni">{ic('laptop')}</span>设备</a>
    <a href="act:sub:wifi.html" class="n"><span class="ni">{ic('wifi')}</span>无线</a>
    <a href="act:sub:sms.html" class="n"><span class="ni">{ic('mail')}</span>{{{{XUNREAD}}}}信息</a>
    <a href="act:sub:settings.html" class="n"><span class="ni">{ic('sliders')}</span>设置</a>
  </div>
''',' home gen-{{GENCLASS}} {{XROOM}}')

page('subpages/signal.html',head('蜂窝网络','每 2 秒刷新')+f'''  <div class="trio"><a href="act:sub:sim.html"><span class="h-sim"><i>{ic('sim')}</i>SIM 卡</span></a><a href="act:sub:find.html"><span class="h-net"><i>{ic('radar')}</i>信号检测</span></a><a href="act:sub:speed.html"><span class="h-data"><i>{ic('speed')}</i>测速</span></a></div>
  {{{{MODEMCARDS}}}}
'''+grp(li('蜂窝数据选项','{{XDATASTATE}}','sub:mobile.html','mobile'),li('网络模式与频段','','sub:lock.html','mode'),li('聚合与断线切换','{{AGGSUM}}','sub:link.html','agg'),li('流量','{{XMONTH}}','sub:data.html','data'),li('网络检测','质量、基站、NAT','sub:check.html','check'))+'''  {{SIGNALCARDS}}
  {{NEIGHBORCARDS}}
'''+END)
page('subpages/find.html','''  {{STATUSBAR}}
  <div class="hero find {{XSIG}}"><div class="subtop"><a href="act:back" class="subback"><span class="bk">'''+ic('back')+'''</span>信号检测</a></div><span class="hk">信号{{XFLEVEL}}</span><span class="num">{{XFVAL}}<i> dBm</i></span><span class="hb">{{XFBARS}}</span><span class="hs">{{XFBEST}}</span></div>
  <div class="fmain">
'''+card('''    <div class="ctitle"><span class="r mut">{{XFRANGE}}</span>最近 60 次</div>
    <div id="pa-hist" class="hist"></div>
''')+card('''    <div class="ctitle"><span class="r mut">{{XFQ}}</span>信号质量 SINR</div>
    <div id="pa-sinr" class="hist"></div>
''')+grp('    {{XFIND}}\n')+note('缓慢移动设备，数值变绿即为较佳位置。5 分钟内不熄屏。')+btn('x:findreset','重新开始')+'  </div>\n')
page('subpages/speed.html',head('测速')+'  <div class="pad">{{XSPSEG}}</div>\n'+srow('测速服务器','','{{XSPSRV}}','{{XSPSRVT}}')+'''  <div class="big">
    <span class="k">{{XSPKIND}}</span>
    <span class="v">{{XSPD}}<i> {{XSPUNIT}}</i></span>
    <span class="bar"><span class="f" style="width:{{XSPPCT}}%"></span></span>
    <span class="s">{{XSPDST}}</span>
  </div>
'''+btn('x:speed','{{XSPDBTN}}','fill')+grp(ro('下载','{{XSPDOWN}}'),ro('上传','{{XSPUP}}'),ro('延迟','{{XSPPING}}'),ro('抖动','{{XSPJIT}}'),ro('节点','{{XSPNODE}}'))+rows(sw('省流量','{{XSPLITE}}','x:splite','XSPLITECLASS'))+grp(li('测速记录','定时测速','sub:stspeeds.html','speeds'))+note('全球网测采用开源程序 speedtaier-cli，非官方客户端。')+END)
page('subpages/devices.html',head('设备','{{XCLIENTS}} 台在线')+BUSY+grp('    {{XDEVS}}\n')+'  {{XBLOCKED}}\n'+END)
page('subpages/device.html',head('设备详情','<a href="act:sub:remark.html">更改备注</a>')+BUSY+'  {{XDHEAD}}\n'+grp('    {{XDINFO}}\n    <div class="dend"></div>\n')+'  {{XDPX}}\n  {{XDBLOCK}}\n'+note('断开后设备可能自动重连。屏蔽后无法连接，可在设备页的“屏蔽的设备”中取消屏蔽。')+END)
page('subpages/egress.html',head('出口')+'  {{XEGLIST}}\n'+note('{{XEGNOTE}}')+END)
page('subpages/limit.html',head('限速')+card('    <div class="srow">下载（Mbps）</div>\n    {{XLIMD}}\n')+card('    <div class="srow">上传（Mbps）</div>\n    {{XLIMU}}\n')+'  {{XLIMNOTE}}\n'+note('硬件加速的流量可能不受限速控制，以测速结果为准。')+END)
page('subpages/remark.html',head('更改备注')+note('当前名称 {{XDNAME}}')+'  <div class="tiles">{{XPRESETS}}</div>\n'+btn('x:edit:name','自定义')+END)
page('subpages/wifi.html',head('无线局域网')+BUSY+'''  {{XWSEG}}
  <div class="{{XWREADY}}"><div id="pa-qr" class="qr"></div></div>
  <div class="qrc">{{XQRCAP}}</div>
'''+grp(kv('名称','{{XSSID}}',lnk('x:edit:ssid','编辑')),kv('密码','{{XKEY}}',lnk('x:edit:key','编辑'),lnk('x:reveal','{{XKEYBTN}}')))
 +grp(li('访客网络','{{XGSTATE}}','sub:guest.html','guest'),li('设备','{{XCLIENTS}} 台','sub:devices.html','devices'),li('信道、带宽与功率','','sub:radio.html','radio'))
 +rows(sw('无线局域网','关闭后，所有设备将断开连接','wifi','WIFICLASS'),sw('2.4 GHz','{{WIFI24STATE}}，最大兼容性','wifi24','WIFI24CLASS'),sw('5 GHz','{{WIFI5STATE}}，速度快，穿墙能力弱','wifi5','WIFI5CLASS'),sw('NFC 快速连接','{{NFCSTATE}}，手机轻触即可连接','nfc','NFCCLASS'))+END)
page('subpages/guest.html',head('访客网络')+BUSY+rows(sw('访客网络','访客专用，与局域网设备隔离','x:guest','XGCLASS'))+'''  <div class="{{XGSHOW}}"><div id="pa-qr" class="qr"></div>
  <div class="qrc">使用相机扫描二维码以加入网络</div></div>
'''+grp(kv('名称','{{XGSSID}}',lnk('x:edit:gssid','编辑')),kv('密码','{{XGKEY}}',lnk('x:edit:gkey','编辑')))+srow('开放时长','{{XGLEFT}}','{{XGTIME}}','到时自动关闭。{{XGCOUNT}}')+END)
page('subpages/sms.html',head('信息','{{XSMSCOUNT}}')+'  {{XSMSFIX}}\n'+grp(li('查询流量与话费','','sub:ask.html','query'),'    {{XSMSCLR}}\n')+'''  {{XSMSSEG}}
  <div class="list">
    {{SMSLIST}}
  </div>
  {{XSMSNOTE}}
  <div class="sheet-hint">下拉收起</div>
'''+END,' {{SHEETCLASS}}')
page('subpages/ask.html',head('{{XASKT}}')+BUSY+'  {{XASKSEG}}\n  {{XCMDS}}\n'+group('信息内容')+grp(kv('号码','{{XTO}}',lnk('x:edit:to','编辑')),kv('内容','{{XTEXT}}',lnk('x:edit:text','编辑')))+btn('x:send','{{XSEND}}','fill {{XSENDCLS}}')+note('{{XASKNOTE}}')+END)
# 设置：全部功能的总目录。分组、名称和顺序三端相同（App 的 more()，网页后台的 NAV），tools/check_menu.py 核对
page('subpages/settings.html',head('设置')
 +group('蜂窝网络')+grp(li('SIM 卡','开关、eSIM','sub:sim.html','sim'),li('蜂窝数据选项','{{XDATASTATE}}','sub:mobile.html','mobile'),li('网络模式与频段','','sub:lock.html','mode'),li('聚合与断线切换','{{AGGSUM}}','sub:link.html','agg'),li('流量','{{XMONTH}}','sub:data.html','data'),li('信息','','sub:sms.html','sms'),li('网络检测','信号、测速','sub:check.html','check'))
 +group('分流与代理')+grp(li('分流','{{XSPLIT}}','sub:stsplit.html','split'),li('代理','{{XPXST}}','sub:proxy.html','proxy'))
 +group('无线局域网与设备')+grp(li('无线局域网','{{SSID}}','sub:wifi.html','wifi'),li('设备','{{XCLIENTS}} 台','sub:devices.html','devices'),li('上网时间','','sub:sttime.html','hours'),li('广告拦截','','sub:stblock.html','block'))
 +group('通用')+grp(li('显示与亮度','{{BRIGHT}}%','sub:screen.html','screen'),li('风扇与散热','{{FANSTATE}}','sub:cool.html','cool'),li('电池','{{BAT}}%','sub:power.html','power'),li('自动维护','','sub:auto.html','auto'),li('备份与恢复','','sub:stbackup.html','backup'),li('检修','','sub:maint.html','maint'),li('关于本机','','sub:about.html','about'),li('重新启动与关机','','menu','off'))+END)
page('subpages/check.html',head('网络检测')
 +grp(li('信号检测','寻找最佳位置','sub:find.html','find'),li('测速','','sub:speed.html','speed'),li('网络质量','延迟、断网记录','sub:stquality.html','quality'))
 +grp(li('信号与基站记录','24 小时、7 天','sub:stsignal.html','signal'),li('周边小区','','sub:stnbr.html','nbr'),li('出口 IP 与延迟','','sub:exit.html','exit'),li('NAT 类型','联机游戏','sub:nat.html','nat'))+END)
# 网络数据：内容由 topflow-linkd 的 /stats/screen 生成，放进 XST
def stp(path,t,right=''): page('subpages/'+path,head(t,right)+BUSY+'  <div class="sd">{{XST}}</div>\n'+END)
page('subpages/data.html',head('流量')+BUSY+'  <div class="sd">{{XST}}</div>\n'+grp(li('蜂窝数据用量','套餐、月报','sub:usage.html','usage'),li('流量排行','设备、卡、网站','sub:strank.html','rank'))+note('导出表格：手机 App“设置”>“流量”。')+END)
stp('strank.html','流量排行')
stp('stdev.html','设备流量')
stp('stquality.html','网络质量')
stp('stsignal.html','信号与基站记录')
stp('stnbr.html','周边小区')
stp('stspeeds.html','测速记录')
stp('sttime.html','上网时间')
stp('sttimedev.html','上网时间')
stp('stblock.html','广告拦截')
stp('stbackup.html','备份与恢复')
stp('stsplit.html','分流')
stp('stsplitk.html','按应用分流')
stp('stsplitto.html','出口')
stp('stsplitdev.html','选择设备')
stp('strp.html','规则与策略组')
stp('strpg.html','策略组')
stp('strprules.html','规则')
stp('strpconns.html','连接记录')
page('subpages/mobile.html',head('蜂窝数据选项')+BUSY+rows(sw('蜂窝数据','{{XDATASTATE}}，{{XDATALINES}}','x:data','XDATACLASS'),sw('数据漫游','{{XROAMSTATE}} {{XROAMNOW}}','x:roam','XROAMCLASS'),sw('漫游时优先保证短信接收','{{XGUARDSTATE}}','x:guard','XGUARDCLASS'))+grp(li('网络选择','{{XNETSEL}}','sub:nets.html','nets'),li('蜂窝数据网络','','sub:apn.html','apn'))+note('部分境外 SIM 卡在 5G SA 漫游时无法接收短信。打开后漫游时停用 SA，5G 仍可使用。')+note('漫游可能会产生额外费用，请先咨询运营商。')+END)
page('subpages/sim.html',head('SIM 卡')+BUSY+'  {{XDVJOB}}\n  {{XSIMS}}\n  {{XSIMNOTE}}\n'+grp(li('管理 eSIM','','sub:esim.html','esim'))+note('停用号码后，此 SIM 卡无法上网，也无法接收短信。关闭蜂窝数据后，仍可接收短信。重新启动后设置保留。')+END)
page('subpages/nets.html',head('网络选择','{{XNETSCAN}}')+'  {{XNETS}}\n'+END)
page('subpages/esim.html',head('eSIM','{{XESSCAN}}')+'  {{XESIM}}\n'+END)
page('subpages/esimone.html',head('eSIM 详情')+'  {{XESONE}}\n'+END)
page('subpages/esimnote.html',head('eSIM 通知')+'  {{XESIM}}\n'+END)
page('subpages/esimmsg.html',head('通知详情')+'  {{XESMSG}}\n'+END)
page('subpages/apn.html',head('蜂窝数据网络')+BUSY+'  {{XDVJOB}}\n'+'  <div class="pad">{{XAPNSEG}}</div>\n'+grp('    {{XAPNLIST}}\n')+'  {{XAPNADD}}\n'+note('可正常上网时无需更改。如需填写用户名和密码，{{XAPNNOTE}}{{XAPNAT}}。')+END)
page('subpages/usage.html',head('蜂窝数据用量')+'  <div class="pad">{{XACCSEG}}</div>\n  <div class="{{XACCONE}}">\n'+'''  <div class="big {{XACCCLS}}">
    <span class="k">{{XACCCAP}}</span>
    <span class="v">{{XMONTH}}</span>
    <span class="bar"><span class="f" style="width:{{XPCT}}%"></span></span>
    <span class="s"><span class="r">{{XRESET}}</span>{{XLEFT}}</span>
  </div>
'''+grp('    {{XACCROWS}}\n')+'  </div>\n'+BUSY+'  <div class="sd">{{XST}}</div>\n  <div class="{{XACCONE}}">\n'+card('''    <div class="ctitle"><span class="r"><span class="lv2">↓</span> {{RXSPEED}}　<span class="up1">↑</span> {{TXSPEED}}</span>实时网速</div>
    <div id="chart-net" class="chart"></div>
''')+rows(sw('网速单位','{{SPUNITSTATE}}','spunit','SPUNITCLASS'))+note('各 SIM 卡单独统计。若要获取最准确的本期用量，请联系运营商。')+'  </div>\n'+END)
page('subpages/plan.html',head('套餐与提醒')+BUSY+'  <div class="pad">{{XACCSEG}}</div>\n'+grp(li('每月流量','{{XPLANQ}}','x:edit:quota'),li('清零日','{{XPLAND}}','sub:day.html'),li('校准已用流量','{{XPLANU}}','x:edit:used'))+rows(sw('流量提醒','{{XACCID}} 用量达 80% 和用尽时提醒','x:limit','XLIMCLASS'))+note('若要获取最准确的本期用量，请联系运营商。')+END)
page('subpages/day.html',head('{{XACCID}} 清零日','每月清零日期')+'  {{XDAYS}}\n'+END)
page('subpages/input.html','''  {{STATUSBAR}}
  <div class="subtop">
    <a href="act:x:cancel" class="ib">取消</a>
    <span class="subname">{{XITITLE}}</span>
    <a href="act:x:clr" class="subclr">清除</a>
  </div>
  <div class="iv"><span class="u">{{XIUNIT}}</span>{{XIVAL}}<span class="cur">|</span></div>
  <div class="ih"><span class="r">{{XICOUNT}}</span><span class="{{XIBAD}}">{{XIHINT}}</span></div>
  <div class="keys">{{XIKEYS}}</div>
''')
def band(t,v,k): return f'    <a href="act:openmodal:{k}" class="dv nd"><span class="dgo">{CH["chev"]}</span><span class="dn">{t}</span><span class="di">{v}</span></a>\n'
page('subpages/tune.html',head('信号优化')+BUSY+'  {{XTUNE}}\n'+btn('x:tune','{{XTUNEGO}}','fill')+btn('x:untune','恢复全部频段')+note('逐一测试频段并锁定最快频段，期间断网 2 至 3 分钟。锁定频段无信号时自动恢复全部频段。')+END)
page('subpages/lock.html',head('网络模式与频段')+grp('    {{XMODES}}\n')+grp(li('信号优化','{{XTUNEST}}','sub:tune.html','tune'),li('小区锁定','{{XCELLSTATE}}','sub:cells.html','cells'))+note('切换时短暂断网。')+group('仅使用选中的频段')+grp(band('5G SA 频段','{{CURSA}}','sa'),band('5G NSA 频段','{{CURNSA}}','nsa'),band('4G 频段','{{CURLTE}}','lte'))+note('选中频段无信号时将断网。')+'  <a href="act:resetband" class="btn">恢复自动选频</a>\n'+END)
page('subpages/link.html',head('聚合与断线切换')+'  {{XDVJOB}}\n'+rows(sw('链路聚合','{{AGGSTATE}}','agg','AGGCLASS'),'    {{AGGPATHS}}\n')+BUSY+'  <div class="sd">{{XST}}</div>\n'+END)
page('subpages/cool.html',head('风扇与散热')+srow('风扇','{{FANSTATE}}','{{FANSEG}}')+srow('液冷','{{LIQSTATE}}','{{LIQSEG}}')+card('    <div class="title">温度</div>\n    {{TEMPS}}\n')+END)
SLIDER=card('''    <div class="srow"><span class="sval">{{BRIGHT}}%</span>亮度</div>
    <a href="act:bright" id="bright-bar" class="slider {{BRIGHTBAR}}"><span class="trk"></span><span class="sfill" style="width:{{BRIGHT}}%"><span class="knb"></span></span></a>
''')
SWATCH=card('    <div class="srow">颜色</div>\n    <div class="swr">'+''.join(f'<a href="act:theme:{i}" class="s{i+1}"><span class="sd" style="background:{t["page"]}"><i style="background:{t["acc"]}"></i><i style="background:{t["card2"]}"></i></span>{t["name"]}</a>' for i,t in enumerate(THEMES))+'</div>\n')
page('subpages/screen.html',head('显示与亮度')+srow('风格','{{XLOOKST}}','{{XLOOKSEG}}','{{XLOOKNOTE}}')+'  <div class="{{XCLEARCLS}}">'+srow('玻璃透明度','','{{XCLEARSEG}}')+'</div>\n'+SWATCH+SLIDER+rows(sw('自动亮度调节','跟随环境光','autobright','AUTOBRIGHTCLASS'),sw('夜间静默','最低亮度，30 秒熄屏','x:night','XNIGHT'))+srow('自动锁定','','{{AUTOOFF}}')+rows(sw('锁屏密码','{{LOCKSTATE}}','locktoggle','LOCKCLASS'),sw('电池百分比','显示在状态栏','batpct','BATPCTCLASS'),sw('状态栏网速','{{SBSPEEDSTATE}}','sbspeed','SBSPEEDCLASS'),sw('灵动岛通知','充电、断网、设备连接时提示','island','ISLANDCLASS'))+srow('双击电源键','','{{XPRESSSEG}}','{{XPRESS}}')+END)
page('subpages/power.html',head('电池','{{BAT}}%')+BUSY+rows(sw('优化电池充电','{{XCHGSTATE}}','x:charge','XCHGCLASS'),sw('无线局域网节能','{{PSMSTATE}}','psm','PSMCLASS'),sw('直供电','接通电源时不经电池供电','dps','DPSCLASS'))+'  {{XCHGNOW}}\n'+note('长时间连接电源时，电量保持在约 80%，以减少电池损耗。外出前可选择“充电至 100%”。')+grp(duo(('{{PWRLBL}}','{{PWR}} W'),('电池温度','{{BATTEMP}}°')),duo(('电池','{{BATV}} V'),('充电器','{{CHGV}} V')),'    <div class="dend"></div>\n')+END)
page('subpages/alerts.html',head('异常提醒')+grp('    {{XALERTS}}\n')+END)
page('subpages/radio.html',head('信道、带宽与功率')+BUSY+'  <div class="pad">{{XRSEG}}</div>\n'+group('信道')+'  <div class="chips2">{{XRCH}}</div>\n'+srow('带宽','MHz','{{XRBW}}','带宽越大速度越快；周边无线局域网较多时，窄带宽更稳定。')+srow('发射功率','{{XRPCT}}','{{XRPW}}','降低功率可省电、降温，但覆盖范围缩小。')+note('建议使用自动信道。每次更改，无线局域网断开约 30 秒。')+END)
page('subpages/auto.html',head('自动维护')+BUSY+rows(sw('断网自动恢复','{{XRECSTATE}}','x:rec','XRECCLASS'),sw('恢复失败时重新启动','{{XRECBOOTSTATE}}','x:recboot','XRECBOOTCLASS'))+note('自动恢复{{XRECEVERY}}检测一次，连续 {{XRECFAILS}} 次失败后重新连接卡 1。备用卡在“聚合与断线切换”中设置。')+rows(sw('每天定时重新启动','{{XRBSTATE}}','x:rb','XRBCLASS'))+grp(li('重新启动时间','','sub:time.html'))+END)
page('subpages/time.html',head('重新启动时间','{{XRBSTATE}}')+BUSY+group('小时')+'  <div class="chips2">{{XRBHOURS}}</div>\n'+group('分钟')+'  <div class="chips2">{{XRBMINS}}</div>\n'+END)
page('subpages/cells.html',head('小区锁定')+BUSY+'  {{XCELLS}}\n'+note('仅在信号频繁切换时使用。锁定后只连接该小区，更换地点前请先解除。')+END)
page('subpages/nat.html',head('NAT 类型')+BUSY+'''  <div class="big">
    <span class="k">运营商侧</span>
    <span class="v">{{XNAT}}</span>
    <span class="s">{{XNATNOTE}}</span>
  </div>
'''+grp(ro('设备防火墙后','{{XNATDEV}}'))+btn('x:nat','检测','fill')+note('数字越小，联机越容易。')+END)
page('subpages/exit.html',head('出口 IP 与延迟')+'''  <div class="big">
    <span class="k">网站识别的地址</span>
    {{XEXIP}}
    <span class="s mut">{{XEXWHO}}</span>
  </div>
'''+grp('    {{XEXROWS}}\n')+btn('x:exit','{{XEXBTN}}','fill')+note('检测设备自身出口，不经代理。')+grp(li('纯净度检测','','sub:purity.html','purity'))+btn('x:redial','{{XRDBTN}}','{{XRDCLS}}')+note('{{XRDNOTE}}')+END)
page('subpages/proxy.html',head('代理')+'  {{XPXTOP}}\n'+rows(sw('代理','{{XPXSUB}}','x:px:on','XPXCLASS'))+grp(li('节点','{{XPXN}}','sub:nodes.html','nodes'),li('节点出站','{{XPXOUT}}','sub:pxout.html','nodeout'),li('纯净度检测','','sub:purity.html','purity'),li('订阅','','sub:subs.html','subs'),li('分流','{{XSPLIT}}','sub:stsplit.html','split'))+rows(sw('断线保护','{{XPXKILL}}','x:px:kill','XPXKILLCLASS'))+note('代理打开时关闭 IPv6，防止流量绕过代理。使用节点的流量在“分流”中设置。')+END)
page('subpages/pxout.html',head('节点出站')+'  {{XPXOUTS}}\n'+note('代理节点经此 SIM 卡连接，流量计入该卡。')+note('境内 SIM 卡连接境外节点易被限速。使用境外 SIM 卡时，请注意漫游费用。')+END)
page('subpages/nodes.html',head('节点','{{XPXTEST}}')+'  {{XPXNODES}}\n'+END)
page('subpages/subs.html',head('订阅')+'''  <div id="pa-qr" class="qr"></div>
  <div class="qrc">手机连接无线局域网后扫码，粘贴订阅链接</div>
  <div class="note">或使用浏览器打开 {{XPXPAIR}}，10 分钟有效。</div>
  {{XPXSUBS}}
'''+END)
page('subpages/purity.html',head('纯净度检测')+'  <div class="big"><span class="k">可信分，满分 100</span>{{XPUV}}</div>\n  {{XPUR}}\n'+btn('x:px:check','{{XPUB}}','fill')+note('综合四个公开数据库，仅供参考。')+END)
page('subpages/maint.html',head('检修')+BUSY+'  {{XCONFBAD}}\n'+grp(li('设备记录','断网、过热','sub:log.html','log'))
 +btn('x:redial','{{XRDBTN}}','{{XRDCLS}}')+note('{{XRDNOTE}}')+btn('x:routes','{{XRTBTN}}','{{XRTCLS}}')+note('{{XRTNOTE}}')
 +rows(sw('状态接口','{{XSHARE}}','x:share','XSHARECLASS'),sw('SSH 登录','{{XSSH}}','x:ssh','XSSHCLASS'),sw('ADB','{{XADB}}','x:adb','XADBCLASS'))+note('状态接口供电脑和小组件读取信号、网速、电量。只读，不含卡号和短信。')+'  {{XFOTA}}\n'
 +btn('x:factory','{{XFCBTN}}','{{XFCCLS}}')+note('重新启动设备后返回此界面。')+END)
page('subpages/log.html',head('设备记录')+'  {{XLOG}}\n'+END)
page('subpages/about.html',head('关于本机')+grp(duo(('型号名称','{{XMODEL}}'),('已运行','{{UPTIME}}')),duo(('软件版本','{{SWVER}}')),duo(('CPU','{{CPUUSAGE}}%，{{CPUTEMP}}°'),('内存','{{MEMDETAIL}}')),duo(('网页管理','{{DHCP_IP}}')),'    <div class="dend"></div>\n')+grp(kv('IMEI','{{IMEI}}',lnk('revealimei','{{IMEIBTN}}')))+END)
page('subpages/cell.html',head('信令读取')+'  {{SIGDETAILCARDS}}\n'+END)
page('subpages/control.html',head('快捷开关')+'''  <div class="cc-grid">
    <a href="act:wifi" class="ccb {{WIFICLASS}}"><span class="ccc" id="cc-wifi"></span><span class="ccl">无线局域网</span></a>
    <a href="act:nfc" class="ccb {{NFCCLASS}}"><span class="ccc" id="cc-nfc"></span><span class="ccl">NFC</span></a>
    <a href="act:dps" class="ccb {{DPSCLASS}}"><span class="ccc" id="cc-dps"></span><span class="ccl">直供电</span></a>
  </div>
  {{CCEXTRA}}
'''+SLIDER+grp(li('重新启动与关机','','menu','off'))+'  <div class="sheet-hint">上滑收起</div>\n',' {{SHEETCLASS}}')
page('menu.html',f'''  <div class="pm-head">
    <div class="pm-title">重新启动与关机</div>
    <div class="pm-sub">{{{{XCLIENTS}}}} 台设备将断网</div>
  </div>
  <div class="pwr">
    <span class="pc"><a href="act:reboot" class="pb h-net {{{{PWRREBCLS}}}}"><i>{ic('restart')}</i>{{{{PWRREBLBL}}}}</a></span>
    <span class="pc"><a href="act:poweroff" class="pb h-off {{{{PWROFFCLS}}}}"><i>{ic('power')}</i>{{{{PWROFFLBL}}}}</a></span>
  </div>
  <a href="act:close" class="btn">取消</a>
  <div class="pm-hint">轻点选中，再次轻点执行</div>
''')
keys=''.join('      <div class="kprow">\n'+''.join(f'        <span class="kpcell"><a href="act:pin:{n}" class="kp">{n}</a></span>\n' for n in r)+'      </div>\n' for r in ('123','456','789'))
page('lockscreen.html','''  {{STATUSBAR}}
  <div class="lockwrap">
    <div class="lock-title">{{LOCKTITLE}}</div>
    <div class="pinbox">
      {{PINDOTS}}
    </div>
    {{LOCKMSG}}
    <div class="keypad">
'''+keys+'''      <div class="kprow">
        <span class="kpcell">{{LOCKAUX}}</span>
        <span class="kpcell"><a href="act:pin:0" class="kp">0</a></span>
        <span class="kpcell"><a href="act:pin:del" class="kp kpx">删除</a></span>
      </div>
    </div>
  </div>
''')
print('ok')
