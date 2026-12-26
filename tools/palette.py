"""第五版配色。界面样式和屏幕程序都从这里取色。
page 底色  card 卡片  card2 按键、未选中  txt 正文  dim 次要  faint 更淡  line 分隔线  acc 主色  ai 主色上的字
ok/info/warn/bad 信号和状态的文字色  knob 开关圆点"""
THEMES = [
 dict(name='夜航', cls='th-ocean', page='#151a38', card='#222b55', card2='#344077', txt='#f4f6ff', dim='#b2bbe0', faint='#8f9bc9', line='#343f72', acc='#4a68f2', ai='#ffffff', ok='#5ce6b0', info='#84c4ff', warn='#ffc766', bad='#ff8f99', knob='#ffffff', off='#46548f', wv='255,255,255'),
 dict(name='苔原', cls='th-sunset', page='#0d2a25', card='#163d36', card2='#235548', txt='#effaf4', dim='#a3c4b7', faint='#83a698', line='#22524a', acc='#35cf98', ai='#04231a', ok='#5ce6b0', info='#84c4ff', warn='#ffc766', bad='#ff9a9f', knob='#ffffff', off='#35705f', wv='255,255,255'),
 dict(name='莓果', cls='th-violet', page='#26132b', card='#392041', card2='#513059', txt='#fff2f8', dim='#d3aecb', faint='#b48dab', line='#4c2c55', acc='#ff7ba5', ai='#3a0720', ok='#5ce6b0', info='#8ccaff', warn='#ffc766', bad='#ff9aa6', knob='#ffffff', off='#6d4778', wv='255,255,255'),
]
# 信号好坏：差、中、良、优（上、下、字）
SIG = [('#ff9f90', '#ff6682', '#3d0512'), ('#ffd670', '#ff9f5e', '#3a1a00'), ('#86cdff', '#6f93ff', '#0a1440'), ('#63e8b4', '#2bc9c6', '#04241f')]
# 图标的颜色按类别分，同一类永远一个颜色，图标用白色：
# net 网络和信号  sim 卡和 eSIM  data 流量和测速  wifi WiFi 和家里的设备  route 走哪里（分流、代理、聚合、远程）  sms 短信  power 电量  sys 设备自己  off 关机
HUE = dict(net='#3d7bff', sim='#7e5bff', data='#ee6c25', wifi='#0e9fb0', route='#dc4f96', sms='#1fa35e', power='#1fa35e', sys='#64719a', off='#f0475a')
# 每个功能的图标和类别。屏幕（make_ui.py）和 App（FEAT）都从这里取，不要在页面里另写
FEAT = dict(
 mobile=('bars','net'), mode=('sliders','net'), find=('radar','net'), tune=('radar','net'), cells=('lock','net'), nat=('globe','net'), nets=('globe','net'), apn=('link','net'), signal=('bars','net'), nbr=('radar','net'), exit=('globe','net'), check=('pulse','net'),
 sim=('sim','sim'), esim=('esim','sim'), scan=('scan','sim'),
 data=('pie','data'), usage=('pie','data'), rank=('bars','data'), quality=('clock','data'), speed=('speed','data'), speeds=('speed','data'), query=('pie','data'),
 wifi=('wifi','wifi'), guest=('user','wifi'), devices=('laptop','wifi'), radio=('radar','wifi'), hours=('clock','wifi'), block=('shield','wifi'),
 split=('split','route'), proxy=('globe','route'), nodes=('radar','route'), subs=('sync','route'), nodeout=('sim','route'), purity=('shield','route'), agg=('merge','route'), remote=('link','route'),
 sms=('mail','sms'), smsclear=('trash','off'), power=('battery','power'),
 screen=('sun','sys'), cool=('snow','sys'), auto=('sync','sys'), maint=('restart','sys'), backup=('down','sys'), export=('down','sys'), about=('info','sys'), log=('info','sys'), web=('globe','sys'), reboot=('restart','sys'), logout=('exit','sys'), off=('power','off'))
# 颜色＝出口：卡 1 蓝、卡 2 橙、卡 3 青、代理节点灰。图表里说的是哪张卡，就用哪张卡的颜色；不分卡的用主色 acc
CARD = ['#6b86ff', '#ee6c25', '#16a9ba', '#8f9bc9']         # 深色底上
CARD_LIGHT = ['#3557f0', '#ee6c25', '#0e9fb0', '#7a849f']   # 浅色底上
DATA = '#ff9340'   # 上传
def admin():
    """网页后台的两套颜色（浅＝晴空，深＝夜航），make_ui.py 写进 admin/www/app.css"""
    mix = lambda a, b, k: '#' + ''.join('%02x' % round(int(a[i:i+2], 16) * k + int(b[i:i+2], 16) * (1 - k)) for i in (1, 3, 5))      # a 占 k
    def one(t, cards, sel, selt, soft):
        v = dict(page=t['page'], card=t['card'], soft=soft, card2=t['card2'], txt=t['txt'], dim=t['dim'], faint=t['faint'], line=t['line'], acc=t['acc'], ai=t['ai'], info=t['info'], off=t['off'], knob=t['knob'], sel=sel, selt=selt)
        for k in ('ok', 'warn', 'bad'): v[k] = t[k]; v[k + 'b'] = mix(t[k], t['card'], .14)
        v.update({'c%d' % (i + 1): c for i, c in enumerate(cards)})
        v.update({'h-' + k: c for k, c in HUE.items()})
        return ';'.join(f'--{k}:{x}' for k, x in v.items())
    L, D = LIGHT, THEMES[0]
    return (':root{color-scheme:light;' + one(L, CARD_LIGHT, mix(L['acc'], L['card'], .13), L['info'], mix(L['page'], L['card'], .55)) + '}\n'
            ':root.dark{color-scheme:dark;' + one(D, CARD, mix(D['acc'], D['card'], .4), '#dfe5ff', mix(D['card2'], D['card'], .4)) + '}\n')
def fill(css, t):
    import re
    c = dict(t, data=DATA, **{'h-' + k: v for k, v in HUE.items()}, **{'c%d' % (i + 1): v for i, v in enumerate(CARD)})
    return re.sub(r'@([a-z][a-z0-9-]*)', lambda m: c[m[1]] if m[1] in c else m[0], css)

# 设计稿用：先用记号色排版，再把记号换成颜色的名字，画板上就能切换底色
ROLES = ['page', 'card', 'card2', 'txt', 'dim', 'faint', 'line', 'acc', 'ai', 'ok', 'info', 'warn', 'bad', 'knob', 'off']
MARK = dict({k: '#0100%02x' % (i + 1) for i, k in enumerate(ROLES)}, wv='1,0,99')
# 屏幕只有深色的三套；App 多一套浅色“晴空”，排第二，和以前存在手机里的编号对得上
LIGHT = dict(name='晴空', cls='th-aurora', page='#ecf0fa', card='#ffffff', card2='#e1e7f5', txt='#141a33', dim='#566080', faint='#6c7694', line='#dfe5f3', acc='#3557f0', ai='#ffffff', ok='#0b7f54', info='#1f62d0', warn='#9a5800', bad='#cc2a48', knob='#ffffff', off='#b9c4df', wv='20,26,51')
APP = [THEMES[0], LIGHT] + THEMES[1:]
