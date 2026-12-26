#!/usr/bin/env python3
"""生成 TopFlow 屏幕界面（方案 A）。
style.css 由 zwrt-devui 1.3.12 的原样式（MIT）换色后再加本设计的版式，保证程序自动拼出来的片段（短信、设备、频段弹窗、测速）也跟着走。"""
import re, sys, os
SRC=sys.argv[1]; OUT=sys.argv[2]
css=open(SRC).read()
# 1) 去掉玻璃和壁纸，换成方案 A 的颜色
css=re.sub(r'/\* Shared styles.*?\*/','/* TopFlow 屏幕界面 · 方案 A\n   基于 zwrt-devui 的 style.css（MIT）换色改版。litehtml：没有 grid、脚本、动画、图片。\n   四套底色对应程序自带的四个主题：海洋=黛 极光=松 日落=赭 紫罗兰=墨。 */',css,flags=re.S)
css=re.sub(r'body\.th-\w+\s*\{[^}]*\}\n?','',css)
css=re.sub(r'\.th-(ocean|aurora|sunset|violet)[^{}]*\{[^}]*\}\n?','',css)
css=css.replace('background: url(glass-thin);','').replace('background: url(glass);','')
for a,b in {'#f2f6fa':'#f4ede0','#93a4b8':'#c8c1b4','#56677a':'#a9a295','#c7d2de':'#f4ede0','#4ade80':'#f4ede0','#fbbf24':'#f4ede0','#f87171':'#f4ede0','#0b1220':'#1f1a14','#a78bfa':'#f4ede0','#f5f3ff':'#f4ede0','#c4b5fd':'#c8c1b4'}.items():
    css=re.sub(a,b,css,flags=re.I)
css+='''
/* ================= 方案 A ================= */
/* 底色 */
body.th-ocean  { background: #22344e; }
body.th-aurora { background: #1f4237; }
body.th-sunset { background: #6a3820; }
body.th-violet { background: #26211c; }
body.mo { background: transparent; }
a { color: #f4ede0; text-decoration: none; }
b { font-weight: 700; }

/* 标题栏 */
.subtop { height: 48px; line-height: 48px; margin: 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.subback { display: block; float: left; width: 64px; min-width: 0; height: 48px; line-height: 48px; margin: 0; padding: 0 0 0 14px; border-radius: 0; text-align: left; font-size: 14px; font-weight: 400; color: #c8c1b4; }
.subname { left: 70px; right: 70px; font-size: 17px; line-height: 48px; }

/* 卡片去掉框，只留分隔线 */
.card { margin: 0; padding: 12px 14px; border: 0; border-radius: 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.title { font-size: 13px; line-height: 18px; font-weight: 700; color: #c8c1b4; }
.title .sub { color: #c8c1b4; }
.sec { font-size: 12px; line-height: 17px; letter-spacing: 0; }
.muted { color: #c8c1b4; }
.card.resetbtn2 { margin: 14px; padding: 0; height: 46px; line-height: 46px; border: 1px solid #c8c1b4; border-radius: 12px; font-size: 14px; font-weight: 700; }
.card.lockcard { padding: 12px 14px; }
.lc-t { font-size: 15px; line-height: 20px; }
.lc-b { font-size: 12px; line-height: 17px; margin-top: 2px; }
a.rev { padding: 4px 0 4px 10px; border-radius: 0; background: transparent; text-decoration: underline; font-weight: 700; }

/* 列表行 */
.li { display: block; height: 52px; line-height: 52px; padding: 0 14px; border-bottom: 1px solid rgba(244,237,224,0.16); font-size: 15px; font-weight: 700; overflow: hidden; }
.liv { float: right; height: 52px; line-height: 52px; font-size: 13px; font-weight: 400; color: #c8c1b4; }
.group { padding: 16px 14px 6px; font-size: 12px; line-height: 16px; font-weight: 700; color: #c8c1b4; }
.rows { padding: 0 14px; }
.row { padding: 10px 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.row + .row { border-top: 0; }
.row .lab { font-size: 15px; line-height: 20px; font-weight: 700; }
.row .lab .st { margin-top: 2px; font-size: 12px; line-height: 17px; font-weight: 400; }

/* 开关 */
.sw { width: 46px; height: 26px; box-sizing: border-box; border-radius: 13px; border: 2px solid #c8c1b4; }
.sw.off { background: transparent; }
.sw.on { background: #f4ede0; border-color: #f4ede0; }
.sw .kn { top: 3px; width: 16px; height: 16px; border-radius: 8px; background: #c8c1b4; }
.sw.off .kn { left: 3px; }
.sw.on .kn { left: 23px; }
.th-ocean  .sw.on .kn { background: #22344e; }
.th-aurora .sw.on .kn { background: #1f4237; }
.th-sunset .sw.on .kn { background: #6a3820; }
.th-violet .sw.on .kn { background: #26211c; }

/* 分段、按钮、滑块 */
.seg { border-radius: 12px; background: transparent; border: 1px solid #c8c1b4; box-sizing: border-box; }
.segc, .seg3 .segc, .seg4 .segc, .seg5 .segc, .seg6 .segc { font-size: 13px; line-height: 18px; padding: 12px 0; font-weight: 700; color: #f4ede0; }
.segc.seg-on { border-radius: 10px; background: #f4ede0; color: #1f1a14; }
.aoff-on, .stsegc.on, .stbtn, .bchip-on { background: #f4ede0; border-color: #f4ede0; color: #1f1a14; }
.slider { height: 14px; margin: 14px 0; background: rgba(244,237,224,0.2); }
.slider .sfill { background: #f4ede0; }
.srow { font-size: 15px; line-height: 20px; font-weight: 700; }
.srow .sval { font-size: 13px; font-weight: 400; color: #c8c1b4; }

/* 信号好坏：差的用签条反白，其余同色，不用红绿 */
.q-good, .q-mid, .ok { color: #f4ede0; }
.q-bad { padding: 0 5px; border-radius: 4px; background: #fbf7ee; color: #1f1a14; }
.q-off { color: #a9a295; }
.acc, .acc2, .l1d, .l2d, .l3d { color: #f4ede0; }
.chip, .gen, .chip.g4, .chip.glte, .chip.g5, .chip.g5p, .chip.g5ga { border-radius: 4px; background: #fbf7ee; color: #1f1a14; }

/* 签条：弹窗、提示 */
.modal { border: 1px solid #e5dccb; border-radius: 12px; background: #fbf7ee; color: #1f1a14; }
.modal .mtitle { color: #1f1a14; }
.modal .smsmdate, .modal .sec, .modal .muted, .modal .row .lab .st { color: #675c4e; }
.modal .smsmbody { color: #1f1a14; line-height: 25px; }
.modal .row { border-bottom: 1px solid #e5dccb; color: #1f1a14; }
.modal .sw.on { background: #2c4d78; border-color: #2c4d78; }
.modal .sw.on .kn { background: #fffdf7; }
.modal .sw.off { border-color: #8d8170; }
.modal .sw.off .kn { background: #8d8170; }
.bchip { border-color: #8d8170; color: #1f1a14; }
.modal .bchip-on { background: #1f1a14; border-color: #1f1a14; color: #fbf7ee; }
.mbtn2 { box-sizing: border-box; height: 46px; line-height: 44px; padding: 0; border: 1px solid #8d8170; border-radius: 12px; background: transparent; color: #1f1a14; }
.mbtn2.prim { background: #2c4d78; border-color: #2c4d78; color: #fffdf7; }
.toast { padding: 12px; border: 1px solid #e5dccb; border-radius: 12px; background: #fbf7ee; color: #1f1a14; font-size: 14px; font-weight: 700; }

/* 首页 */
.home .dots { display: none; }
.hero { display: block; position: relative; height: 80px; padding: 10px 14px 0; }
.hero .k { display: block; font-size: 12px; line-height: 16px; color: #c8c1b4; }
.hero .num { display: block; font-size: 52px; line-height: 58px; font-weight: 700; }
.hero .num i { font-style: normal; font-size: 15px; font-weight: 400; color: #c8c1b4; }
.hero .side { position: absolute; right: 14px; top: 14px; width: 130px; text-align: right; }
.hero .side .op { display: block; margin-top: 10px; font-size: 14px; line-height: 19px; font-weight: 700; white-space: nowrap; overflow: hidden; }
.hero .side .bd { display: block; font-size: 12px; line-height: 17px; color: #c8c1b4; white-space: nowrap; overflow: hidden; }
/* RSRP/SINR/PCI 这些令牌只有 5G 读数；没连 5G 时换成 4G 版，避免显示 0 */
.nr { display: none; }
.gen-g5 .nr, .gen-g5p .nr, .gen-g5ga .nr { display: block; }
.gen-g5 .nonr, .gen-g5p .nonr, .gen-g5ga .nonr { display: none; }
.cells { display: table; table-layout: fixed; width: 292px; margin: 0 14px; border-top: 1px solid rgba(244,237,224,0.16); border-bottom: 1px solid rgba(244,237,224,0.16); }
.cells .c { display: table-cell; padding: 5px 0; }
.cells .ck { display: block; font-size: 11px; line-height: 15px; color: #c8c1b4; }
.cells .cv { display: block; font-size: 15px; line-height: 20px; font-weight: 700; white-space: nowrap; }
.rate { height: 34px; line-height: 34px; margin: 0 14px; overflow: hidden; font-size: 16px; font-weight: 700; }
.rate .up { margin-left: 14px; }
.rate .sum { float: right; font-size: 12px; font-weight: 400; color: #c8c1b4; }
/* 三路网络 */
.mdm { padding: 0 14px; border-bottom: 0; }
.home .mdm .title, .home .mdm .mr { display: none; }
.mrow { padding: 5px 0 5px; border-top: 1px solid rgba(244,237,224,0.16); }
.mh .chip { height: 18px; line-height: 18px; padding: 0 5px; margin-top: 2px; font-size: 12px; }
.mo { font-size: 14px; }
.mst { font-size: 12px; color: #f4ede0; }
.mst.muted { color: #a9a295; }
.mst.q-mid { margin-top: 2px; padding: 0 5px; border-radius: 4px; height: 18px; line-height: 18px; background: #fbf7ee; color: #1f1a14; }
.mm { margin-top: 1px; font-size: 14px; line-height: 19px; }
.mr { font-size: 12px; line-height: 17px; color: #c8c1b4; }
.mr .acc, .mr .acc2 { color: #c8c1b4; }
.mdm .title { padding: 12px 0 8px; }
/* 聚合与散热 */
.pair { display: table; table-layout: fixed; width: 292px; margin: 0 14px; border-top: 1px solid rgba(244,237,224,0.16); }
.pair .p { display: table-cell; padding: 6px 0; }
.pair .ck { display: block; font-size: 11px; line-height: 15px; color: #c8c1b4; }
.pair .cv { display: block; font-size: 14px; line-height: 19px; font-weight: 700; }
/* 底栏：锁屏时程序不输出圆点，底栏也跟着隐藏，给“长按解锁”让位 */
.nav { display: none; }
.dots + .nav { display: table; }
.nav { position: absolute; left: 0; bottom: 0; table-layout: fixed; width: 320px; height: 52px; border-top: 1px solid rgba(244,237,224,0.16); }
.nav .n { display: table-cell; height: 52px; line-height: 52px; text-align: center; font-size: 14px; font-weight: 700; white-space: nowrap; }

/* WiFi、设备、短信 */
.kv { padding: 12px 14px; border-bottom: 1px solid rgba(244,237,224,0.16); overflow: hidden; }
.kv .ck { display: block; font-size: 12px; line-height: 16px; color: #c8c1b4; }
.kv .cv { display: block; font-size: 20px; line-height: 28px; font-weight: 700; }
.kv .cvs { display: block; font-size: 15px; line-height: 21px; font-weight: 700; }
.kv .act { float: right; height: 44px; line-height: 44px; padding-left: 16px; font-size: 14px; font-weight: 700; text-decoration: underline; }
.list { padding: 0 14px; }
.cli { height: 50px; line-height: 50px; padding: 0; border-bottom: 1px solid rgba(244,237,224,0.16); font-size: 15px; }
.cli + .cli { border-top: 0; }
.cli .cip { font-size: 13px; }
.cli.muted { text-align: center; border-bottom: 0; }
.sms { padding: 11px 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.sms + .sms { border-top: 0; }
.smsh { line-height: 20px; }
.smsn { font-size: 15px; font-weight: 400; }
.sms.un .smsn { font-weight: 700; }
.smsd { font-size: 12px; }
.smsp { font-size: 13px; line-height: 18px; }
.note { padding: 12px 14px; font-size: 12px; line-height: 18px; color: #c8c1b4; }
.aggp { height: 38px; line-height: 38px; border-top: 1px solid rgba(244,237,224,0.16); font-size: 14px; }
.aggp .ad.on { background: #f4ede0; }
.aggp .ad.off { box-sizing: border-box; border: 2px solid #a9a295; background: transparent; }

/* 屏幕颜色名：程序里叫海洋、极光，这里按主题显示设计里的名字 */
.cn1, .cn2, .cn3, .cn4 { display: none; }
.th-ocean .cn1, .th-aurora .cn2, .th-sunset .cn3, .th-violet .cn4 { display: inline; }

/* 控制中心 */
.ccc { box-sizing: border-box; border: 2px solid #c8c1b4; background: transparent; }
.ccb.on .ccc { background: #f4ede0; border-color: #f4ede0; }
.ccl { color: #f4ede0; }

/* 重启与关机 */
.pwr { display: table; table-layout: fixed; width: 292px; margin: 0 14px; border-spacing: 0; }
.pwr .pc { display: table-cell; padding: 0 4px; }
.pwr .pb { display: block; height: 104px; line-height: 104px; border: 1px solid #c8c1b4; border-radius: 12px; text-align: center; font-size: 17px; font-weight: 700; }
.pwr .pb.armed { background: #fbf7ee; border-color: #fbf7ee; color: #1f1a14; }
.btn { display: block; height: 46px; line-height: 46px; margin: 14px 18px 0; border: 1px solid #c8c1b4; border-radius: 12px; text-align: center; font-size: 14px; font-weight: 700; }
.pm-head { padding-top: 84px; padding-bottom: 30px; }

/* 密码键盘 */
a.kp { border-radius: 12px; width: 88px; height: 60px; line-height: 59px; font-size: 24px; background: rgba(244,237,224,0.14); }
a.kp.kpx { background: transparent; }
.kprow { margin-bottom: 8px; }
.pin-slots .dot { background: #f4ede0; }
.ring { border-color: #c8c1b4; }
.pin-del { border-radius: 12px; border: 1px solid #c8c1b4; }
.lock-err { border-radius: 12px; background: #fbf7ee; color: #1f1a14; }

/* 测速 */
.st-card { margin: 0; padding: 12px 14px; border: 0; border-radius: 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.stsegc { border: 1px solid #c8c1b4; border-radius: 12px; background: transparent; color: #f4ede0; }
.stbtn { border-radius: 12px; }
.func-tile { display: block; height: 52px; margin: 0; padding: 0 14px; border: 0; border-radius: 0; border-bottom: 1px solid rgba(244,237,224,0.16); }
.func-ic, .func-desc { display: none; }
.func-name { padding: 0; font-size: 15px; line-height: 52px; }
.func-go { height: 52px; line-height: 52px; font-size: 13px; color: #c8c1b4; }
.chart { background: rgba(0,0,0,0.18); }
'''
os.makedirs(OUT+'/subpages',exist_ok=True); os.makedirs(OUT+'/functions',exist_ok=True)
open(OUT+'/style.css','w').write(css)

def page(path,body,cls=''):
    open(f'{OUT}/{path}','w').write(f'''<!DOCTYPE html>
<html lang="zh-CN">
<head><meta charset="UTF-8"><link rel="stylesheet" href="style.css"></head>
<body class="{{{{THEME}}}}{cls}">
{body}</body>
</html>
''')
def head(t,back='act:backfunc',cls=''): return f'''  {{{{STATUSBAR}}}}
  <div class="subtop">
    <a href="{back}" class="subback">返回</a>
    <span class="subname">{t}</span>
  </div>
'''
SET='act:sub:settings.html'
END='  {{TOAST}}\n  <div class="pgpad"></div>\n'
def sw(t,st,act,k): return f'''    <a href="act:{act}" class="row">
      <span class="lab">{t}<span class="st">{st}</span></span>
      <span class="ctrl"><span class="sw {{{{{k}}}}}"><span class="kn"></span></span></span>
    </a>
'''
def li(t,v,act): return f'  <a href="act:{act}" class="li"><span class="liv">{v}</span>{t}</a>\n'
def kv(k,v,act='',cls='cv'): return f'  <div class="kv">{act}<span class="ck">{k}</span><span class="{cls}">{v}</span></div>\n'

page('00-home.html','''  {{STATUSBAR}}
  <!-- 连着 5G：大号 RSRP -->
  <a href="act:sub:signal.html" class="hero nr">
    <span class="k">信号强度 RSRP</span>
    <span class="num">{{RSRP}} <i>dBm</i></span>
    <span class="side"><span class="chip">{{GEN}}</span><span class="op">{{OPER}}</span><span class="bd">{{BAND}}</span></span>
  </a>
  <div class="nr"><div class="cells">
    <span class="c"><span class="ck">SINR</span><span class="cv">{{SINR}} dB</span></span>
    <span class="c"><span class="ck">RSRQ</span><span class="cv">{{RSRQ}} dB</span></span>
    <span class="c"><span class="ck">PCI</span><span class="cv">{{PCI}}</span></span>
    <span class="c"><span class="ck">5QI</span><span class="cv">{{QCI}}</span></span>
  </div></div>
  <!-- 没连 5G：换成大号运营商，信号看下面三路 -->
  <a href="act:sub:signal.html" class="hero nonr">
    <span class="k">当前网络</span>
    <span class="num" style="font-size:30px">{{OPER}}</span>
    <span class="side"><span class="chip">{{GEN}}</span><span class="op">{{WAN}}</span></span>
  </a>
  <div class="rate"><span class="sum">三路合计</span>↓ {{RXSPEED}}<span class="up">↑ {{TXSPEED}}</span></div>
  {{MODEMCARDS}}
  <div class="pair">
    <a href="act:sub:link.html" class="p"><span class="ck">聚合</span><span class="cv">{{AGGSUM}}</span></a>
    <a href="act:sub:link.html" class="p"><span class="ck">风扇</span><span class="cv">{{FANSTATE}}</span></a>
  </div>
  {{TOAST}}
  {{DOTS}}
  <div class="nav">
    <a href="act:sub:signal.html" class="n">网络</a>
    <a href="act:sub:devices.html" class="n">设备 {{CLIENTS}}</a>
    <a href="act:sub:wifi.html" class="n">WiFi</a>
    <a href="act:sub:sms.html" class="n">短信</a>
    <a href="act:sub:settings.html" class="n">设置</a>
  </div>
''',' home gen-{{GENCLASS}}')

page('subpages/signal.html',head('网络详情')+'''  {{MODEMCARDS}}
'''+li('网络模式与频段','','sub:lock.html')+'''  {{SIGNALCARDS}}
  {{NEIGHBORCARDS}}
  {{STFUNCTIONTILE}}
'''+END)
page('subpages/devices.html',head('设备 · {{CLIENTS}} 台在线')+'''  <div class="list">
    {{CLIENTLIST}}
  </div>
  <div class="note">只列出连着 WiFi 的设备。拉黑和改备注请用手机打开 {{DHCP_IP}}。</div>
'''+END)
page('subpages/wifi.html',head('连 WiFi')
 +kv('WiFi 名称','{{SSID}}')+kv('密码','{{KEY}}','<a href="act:revealkey" class="act">{{KEYBTN}}</a>')
 +'  <div class="rows">\n'+sw('WiFi','关闭后所有设备会断开','wifi','WIFICLASS')+sw('2.4 GHz','{{WIFI24STATE}} · 传得远，老设备也能连','wifi24','WIFI24CLASS')+sw('5 GHz','{{WIFI5STATE}} · 更快，但穿墙弱','wifi5','WIFI5CLASS')+sw('NFC 碰一碰','{{NFCSTATE}} · 手机碰一下就能连','nfc','NFCCLASS')+'  </div>\n'
 +li('已连接设备','{{CLIENTS}} 台','sub:devices.html')
 +'  <div class="note">改名称和密码请用手机打开 {{DHCP_IP}}。加密方式：{{ENC}}。</div>\n'+END)
page('subpages/sms.html',head('短信')+'''  <div class="list">
    {{SMSLIST}}
  </div>
  <div class="sheet-hint">下拉收起</div>
'''+END,' {{SHEETCLASS}}')
page('subpages/settings.html',head('设置')+'''  <div class="group">网络</div>
'''+li('网络模式与频段','','sub:lock.html')+li('聚合与散热','{{AGGSUM}}','sub:link.html')+li('WiFi','{{SSID}}','sub:wifi.html')+li('流量','{{RXBYTES}}','sub:usage.html')
 +'''  <div class="group">本机</div>
'''+li('屏幕','{{BRIGHT}}%','sub:screen.html')+li('省电与供电','{{BAT}}%','sub:power.html')+li('关于本机','{{MODEL}}','sub:about.html')+li('重启与关机','','menu')+END)
page('subpages/lock.html',head('网络模式与频段',SET)+'''  <div class="card">
    <div class="title">网络模式</div>
    {{NETSEG}}
    <div class="sec">切换后会断网几秒，然后自动重连。</div>
  </div>
  <a href="act:openmodal:sa" class="card lockcard"><div class="lc-t">5G SA 频段</div><div class="lc-b">{{CURSA}}</div></a>
  <a href="act:openmodal:nsa" class="card lockcard"><div class="lc-t">5G NSA 频段</div><div class="lc-b">{{CURNSA}}</div></a>
  <a href="act:openmodal:lte" class="card lockcard"><div class="lc-t">4G 频段</div><div class="lc-b">{{CURLTE}}</div></a>
  <div class="note">选中的频段没有信号时会断网。</div>
  <a href="act:resetband" class="card resetbtn2">恢复自动选频</a>
'''+END)
page('subpages/link.html',head('聚合与散热',SET)+'  <div class="rows">\n'+sw('链路聚合','{{AGGSTATE}}','agg','AGGCLASS')+'''    {{AGGPATHS}}
  </div>
  <div class="card">
    <div class="srow"><span>风扇</span><span class="sval">{{FANSTATE}}</span></div>
    {{FANSEG}}
  </div>
  <div class="card">
    <div class="srow"><span>液冷</span><span class="sval">{{LIQSTATE}}</span></div>
    {{LIQSEG}}
  </div>
  <div class="card">
    <div class="title">温度</div>
    {{TEMPS}}
  </div>
'''+END)
page('subpages/usage.html',head('流量',SET)+kv('5G 本次连接下载','{{RXBYTES}}')+kv('5G 本次连接上传','{{TXBYTES}}')+'''  <div class="card">
    <div class="ctitle">实时网速<span class="r">↓ {{RXSPEED}}　↑ {{TXSPEED}}</span></div>
    <div id="chart-net" class="chart"></div>
  </div>
  <div class="rows">
'''+sw('网速单位','{{SPUNITSTATE}}','spunit','SPUNITCLASS')+'  </div>\n  <div class="note">套餐和本月用量请用手机打开 {{DHCP_IP}} 查看。</div>\n'+END)
COLOR='<span class="cn1">黛</span><span class="cn2">松</span><span class="cn3">赭</span><span class="cn4">墨</span>'
page('subpages/screen.html',head('屏幕',SET)+'  <div class="rows">\n'+sw('自动亮度','跟着周围光线调节','autobright','AUTOBRIGHTCLASS')+'''  </div>
  <div class="card">
    <div class="srow"><span>亮度</span><span class="sval">{{BRIGHT}}%</span></div>
    <a href="act:bright" id="bright-bar" class="slider {{BRIGHTBAR}}"><span class="sfill" style="width:{{BRIGHT}}%"></span></a>
  </div>
  <div class="card">
    <div class="srow"><span>熄屏时间</span></div>
    {{AUTOOFF}}
  </div>
'''+li('颜色',COLOR+' · 点一下换一种','theme')+'  <div class="rows">\n'+sw('锁屏密码','{{LOCKSTATE}}','locktoggle','LOCKCLASS')+sw('电量百分比','显示在状态栏','batpct','BATPCTCLASS')+sw('状态栏网速','{{SBSPEEDSTATE}}','sbspeed','SBSPEEDCLASS')+'  </div>\n'+END)
page('subpages/power.html',head('省电与供电',SET)+kv('电量','{{BAT}}%')+'  <div class="rows">\n'+sw('WiFi 节能','{{PSMSTATE}}','psm','PSMCLASS')+sw('直供电','插电时直接供电，减少电池损耗','dps','DPSCLASS')+'''  </div>
  <div class="card"><table class="grid2">
    <tr><td class="gl">{{PWRLBL}} <b>{{PWR}} W</b></td><td>电池温度 <b>{{BATTEMP}}°</b></td></tr>
    <tr><td class="gl">电池 <b>{{BATV}} V</b></td><td>充电器 <b>{{CHGV}} V</b></td></tr>
  </table></div>
'''+END)
page('subpages/about.html',head('关于本机',SET)+kv('型号','{{MODEL}}',cls='cvs')+kv('系统版本','{{SWVER}}',cls='cvs')+kv('IMEI','{{IMEI}}','<a href="act:revealimei" class="act">{{IMEIBTN}}</a>','cvs')+kv('网页管理','{{DHCP_IP}}',cls='cvs')+kv('已运行','{{UPTIME}}',cls='cvs')+kv('CPU','{{CPUUSAGE}}% · {{CPUTEMP}}°',cls='cvs')+kv('内存','{{MEMDETAIL}}',cls='cvs')+END)
page('subpages/cell.html',head('信令读取')+'  {{SIGDETAILCARDS}}\n'+END)
page('subpages/speedtest.html',head('测速')+'''  {{STGAUGE}}
  {{STCHART}}
  <div class="st-card st-options">
    <div class="st-caption">测速源</div>{{STSRCSEG}}
    <div class="st-caption">方向</div>{{STDIRSEG}}
    <div class="st-caption">时长</div>{{STDURSEG}}
    {{STLOOPHINT}}
  </div>
  <div class="st-actionbar">{{STACTION}}</div>
  {{STLOGCARD}}
  {{STINSTALL}}
'''+END)
page('subpages/control.html',head('快捷开关')+'''  <div class="cc-grid">
    <a href="act:wifi" class="ccb {{WIFICLASS}}"><span class="ccc" id="cc-wifi"></span><span class="ccl">WiFi</span></a>
    <a href="act:nfc" class="ccb {{NFCCLASS}}"><span class="ccc" id="cc-nfc"></span><span class="ccl">NFC</span></a>
    <a href="act:dps" class="ccb {{DPSCLASS}}"><span class="ccc" id="cc-dps"></span><span class="ccl">直供电</span></a>
  </div>
  {{CCEXTRA}}
  <div class="card">
    <div class="srow"><span>亮度</span><span class="sval">{{BRIGHT}}%</span></div>
    <a href="act:bright" id="bright-bar" class="slider {{BRIGHTBAR}}"><span class="sfill" style="width:{{BRIGHT}}%"></span></a>
  </div>
'''+li('重启与关机','','menu')+'  <div class="sheet-hint">上滑收起</div>\n  {{TOAST}}\n',' {{SHEETCLASS}}')
page('menu.html','''  <div class="pm-head">
    <div class="pm-title">重启与关机</div>
    <div class="pm-sub">{{CLIENTS}} 台设备会断网</div>
  </div>
  <div class="pwr">
    <span class="pc"><a href="act:reboot" class="pb {{PWRREBCLS}}">{{PWRREBLBL}}</a></span>
    <span class="pc"><a href="act:poweroff" class="pb {{PWROFFCLS}}">{{PWROFFLBL}}</a></span>
  </div>
  <a href="act:close" class="btn">取消</a>
  <div class="pm-hint">点一下选中，再点一次才会执行</div>
''')
keys=''.join('      <div class="kprow">\n'+''.join(f'        <span class="kpcell"><a href="act:pin:{n}" class="kp">{n}</a></span>\n' for n in r)+'      </div>\n' for r in ('123','456','789'))
page('lockscreen.html','''  {{STATUSBAR}}
  <div class="lockwrap">
    <div class="lock-title">{{LOCKTITLE}}</div>
    <div class="pinbox">
      {{PINDOTS}}
      <a href="act:pin:del" class="pin-del">删除</a>
    </div>
    {{LOCKMSG}}
    <div class="keypad">
'''+keys+'''      <div class="kprow">
        <span class="kpcell">{{LOCKAUX}}</span>
        <span class="kpcell"><a href="act:pin:0" class="kp">0</a></span>
        <span class="kpcell"></span>
      </div>
    </div>
  </div>
''')
print('ok')
