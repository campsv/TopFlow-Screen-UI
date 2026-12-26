#!/usr/bin/env python3
"""运营商图标：把几套开源图标统一成同样大小，白底变透明（自己带彩色底的留着），再写一份“网络号 → 图标”的表。
用法: make_logos.py LUCI_APP_5GMODEM CARRIER_EXPLODE CAMARA_LANDSCAPE   输出到 tools/logos/（make_ui.py 和 app/build.py 会带上它）

图形来源（商标属于各运营商，这里只用来认出是哪家网络）：
  fildunsky/luci-app-5gmodem   GPL-3.0   大部分图标、运营商和网络号的对应
  AlecDusheck/carrier-explode  MIT       上面没有的（港澳台、日本、新加坡等），只取画了真实标志的，不用只写字母的
  camaraproject/camara-landscape  Apache-2.0  香港 csl、新加坡 StarHub、葡萄牙 MEO 和 NOS，以及 Rogers、Telenor、Telstra 的矢量图、TELUS 的横排标志（会员标志）"""
import base64, glob, io, os, re, shutil, sys
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage
from playwright.sync_api import sync_playwright
G, M, C = sys.argv[1:4]; HERE = os.path.dirname(os.path.abspath(__file__)); OUT = HERE + '/logos'; PX = 72
RES = G + '/luci-app-5gmodem/'
svgs = {}
for d in ('tools/operator-icons', 'htdocs/luci-static/resources/icons/5gmodem'):
    for f in glob.glob(f'{RES}{d}/op-*.svg'): svgs.setdefault(os.path.basename(f)[3:-4], f)
for x in ('sim', 'nosim'): svgs.pop(x, None)
# the MIT set: name there -> name here
MIT = {n: n for n in ('smartone ctm singtel m1 softbank chunghwa-telecom rakuten-mobile true maxis '
       'swisscom sunrise windtre iliad proximus kpn odido telia tele2 vivacom yettel nova '
       'etisalat du stc mobily omantel batelco pelephone one-nz 2degrees giffgaff lebara '
       'grameenphone banglalink dialog mobitel ncell unitel-mongolia mobicom metfone smart-axiata personal tigo '
       'kyivstar lifecell').split()}
for a, b in MIT.items():
    f = f'{M}/apps/site/static/carriers/{a}.svg'
    if os.path.exists(f) and b not in svgs: svgs['~' + b] = f
WIDE = {'csl': 6, 'starhub': 8, 'meo': 7, 'nos': 7}                  # padding on a white tile
for n in WIDE: svgs.setdefault(n, f'{C}/hosted_logos/{n}.svg')
VEC = {'rogers': '0 0 75 74.7', 'telenor': '2 5 279 257', 'telstra': '0 0 874 1000', 'telus': '0 0 339 112'}             # the first set has these as small pictures: the symbol cut from the vector one
for n in VEC: svgs[n] = f'{C}/hosted_logos/{n}.svg'
CARD = re.compile(r'd="M17\.75 5C12\.3652 5 8 8\.92869 8 13\.775V50\.225[^"]*"')
SQ = 'd="M20 9.5H44A12 12 0 0 1 56 21.5V45.5A12 12 0 0 1 44 57.5H20A12 12 0 0 1 8 45.5V21.5A12 12 0 0 1 20 9.5Z"'
def norm(name, f):
    s = open(f, encoding='utf8').read()
    if name in WIDE: return s
    if name in VEC: return re.sub(r'<svg([^>]*?)>', lambda m: '<svg' + re.sub(r'\s(width|height|viewBox)="[^"]*"', '', m[1]) + f' viewBox="{VEC[name]}">', s, count=1)
    if name[0] == '~': return re.sub(r'viewBox="0 0 24 24"', 'viewBox="0.5 0.5 23 23"', s, count=1)
    s = re.sub(r'<path[^>]*stroke="[^"]*"[^>]*?/>|<path[^>]*?/>', lambda m: '' if CARD.search(m[0]) and 'stroke=' in m[0] and 'fill="#' not in m[0] and 'fill="white"' not in m[0] else m[0], s)   # the SIM outline
    s = CARD.sub(SQ, s)
    s = re.sub(r'<svg([^>]*?)>', lambda m: '<svg' + re.sub(r'\s(width|height|viewBox)="[^"]*"', '', m[1]) + ' viewBox="8 9.5 48 48">', s, count=1)
    return s
# 白底去掉：这些图标里面的白色是图案的一部分（实心底上的白字），留着（3 是白字黑边，深底上也一样）；其余图标里圈住的白色也是底，一起变透明
KEEP = set('three tri axis djezzy ee jio lg-uplus mtnl plus telkomsel vodacom vodafone yas china-broadnet ethio'.split())
def lab(c):
    """sRGB 0..1 -> OKLab"""
    l = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    m = np.cbrt(l @ np.array([[.4122214708, .2119034982, .0883024619], [.5363325363, .6806995451, .2817188376], [.0514459929, .1073969566, .6299787005]]))
    return m @ np.array([[.2104542553, 1.9779984951, .0259040371], [.7936177850, -2.4285922050, .7827717662], [-.0040720468, .4505937099, -.8086757660]])
def rgb(o):
    m = (o @ np.array([[1, 1, 1], [.3963377774, -.1055613458, -.0894841775], [.2158037573, -.0638541728, -1.2914855480]])) ** 3
    l = np.clip(m @ np.array([[4.0767416621, -1.2684380046, -.0041960863], [-3.3077115913, 2.6097574011, -.7034186147], [.2309699292, -.3413193965, 1.7076147010]]), 0, 1)
    return np.where(l <= .0031308, l * 12.92, 1.055 * l ** (1 / 2.4) - .055)
def cut(name, png, rim, blur):
    """白底的图标：白底变透明，图案放大到占满；长条形的比方块宽，不缩成一小条。返回（浅底用的, 深底用的或 None）；自己带彩色底的原样返回。"""
    t = Image.open(io.BytesIO(png)).convert('RGBA'); n = t.width
    w = Image.new('RGB', t.size, 'white'); w.paste(t, (0, 0), t); c = np.asarray(w).astype(float) / 255; e = round(n * .045)
    ground = [c[y, x].min() for y, x in ((n // 2, e), (n // 2, n - 1 - e), (e, n // 2), (n - 1 - e, n // 2), (e, n // 4), (e, n * 3 // 4))]
    if sum(v > .955 for v in ground) < 5: return t.resize((PX, PX), Image.BOX), None
    if rim:                                                                         # these tiles have a thin grey rim
        m = Image.new('L', t.size); ImageDraw.Draw(m).rounded_rectangle((e, e, n - 1 - e, n - 1 - e), n * .24, fill=255); c = np.where((np.asarray(m) > 127)[..., None], c, 1)
    white = c.min(2) > (.9 if blur else .955); lb, k = ndimage.label(white); size = np.bincount(lb.ravel())
    out = lb == lb[0, 0]
    if name not in KEEP: out |= white & (size[lb] > (4 if blur else 60))
    band = 16 if blur else 3; d = ndimage.distance_transform_edt(~out)                  # pictures inside an SVG have soft edges
    _, (iy, ix) = ndimage.distance_transform_edt(d <= band, return_indices=True)       # the solid colour next to each edge pixel
    F = c[iy, ix]; v = 1 - F; al = np.clip(((1 - c) * v).sum(2) / np.maximum((v * v).sum(2), 1e-6), 0, 1)
    al = np.where(d > band, 1, np.where(out, 0, al)); col = np.where((d > band)[..., None], c, F)
    ys, xs = np.where(al > .1); box = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
    def tile(col):
        p = Image.fromarray((np.dstack([col * al[..., None], al]) * 255 + .5).astype('uint8'), 'RGBA').crop(box)      # premultiplied while it is resized
        r = p.width / p.height; k = .97 * PX * (min(r ** -.36, 2.6 / r) if r > 1.1 else 1) / p.height if r > 1 else .97 * PX / p.height      # a long one is lower but wider than the square ones
        p = p.resize((max(1, round(p.width * k)), max(1, round(p.height * k))), Image.LANCZOS); W = max(PX, p.width + 2)
        o = Image.new('RGBA', (W, PX)); o.paste(p, ((W - p.width) // 2, (PX - p.height) // 2)); q = np.asarray(o).astype(float)
        A = q[..., 3:]; return Image.fromarray(np.dstack([np.clip(q[..., :3] * 255 / np.maximum(A, 1), 0, 255), A]).round().astype('uint8'), 'RGBA')
    # for a dark ground: black turns white, navy a brighter blue of the same hue, a red that is bright enough stays
    lin = np.where(col <= .04045, col / 12.92, ((col + .055) / 1.055) ** 2.4); Y = np.maximum(lin @ np.array([.2126, .7152, .0722]), 1e-4); o = lab(col)
    C = np.hypot(o[..., 1], o[..., 2]); red = np.clip(1.6 - np.abs(np.arctan2(o[..., 2], o[..., 1]) - .45) / .5, 0, 1); T = .23 - .02 * red
    grey = np.clip((.065 - C) / .03, 0, 1); T = T * (1 - grey) + .8 * grey * (Y < .3) + grey * .1
    dark = (Y < .8 * T) & (al > .5)
    o[..., 1:] *= np.where(Y < T, 1 - grey, 1)[..., None]
    if name in ('three', 'tri') or dark.sum() < .04 * (al > .5).sum(): return tile(col), None
    f = np.where(Y < T, np.cbrt(T * (.85 + .15 * Y / T) / Y), 1); f = np.maximum(f, 1)
    b = rgb(o * f[..., None]); lin = np.where(b <= .04045, b / 12.92, ((b + .055) / 1.055) ** 2.4); y = lin @ np.array([.2126, .7152, .0722])
    k = np.where(Y < T, np.clip((T * (.85 + .15 * Y / T) - y) / (1 - y), 0, 1), 0)[..., None]; lin = lin + (1 - lin) * k      # a pure blue or black gets there with white
    return tile(col), tile(np.where(lin <= .0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - .055))
shutil.rmtree(OUT, ignore_errors=True); os.makedirs(OUT)
with sync_playwright() as p:
    b = p.chromium.launch(); g = b.new_page(viewport={'width': PX, 'height': PX}, device_scale_factor=8)
    for n, f in sorted(svgs.items()):
        u = 'data:image/svg+xml;base64,' + base64.b64encode(norm(n, f).encode()).decode()
        g.set_content(f'<body style="margin:0;background:transparent"><img src="{u}" style="display:block;width:{PX}px;height:{PX}px;border-radius:{PX * .24}px;object-fit:contain;' + (f'box-sizing:border-box;background:#fff;padding:{WIDE[n]}px' if n in WIDE else f'box-sizing:border-box;background:#fff;padding:5px' if n in VEC else '') + '">')
        g.wait_for_function('document.images[0].complete')
        m = n.lstrip('~'); light, dark = cut(m, g.screenshot(omit_background=True), n[0] == '~', n not in VEC and '<image' in open(f, encoding='utf8').read()); light.save(f'{OUT}/{m}.png')
        if dark: dark.save(f'{OUT}/{m}-d.png')                                  # for a dark ground, where the colours need it
    b.close()

# ---- which network is whose: "MCC MNC icon", numbers as the modem gives them (no leading zeros)
norm_name = lambda t: re.sub(r'(lte|[345]g)$', '', re.sub('[^a-z0-9]', '', t.lower().replace('é', 'e').replace('ü', 'u')))
have = {n.lstrip('~') for n in svgs}; code, alias = {}, {}
def put(plmn, icon, over=False):
    k = (int(plmn[:3]), int(plmn[3:]))
    if icon in have and (over or k not in code): code[k] = icon
for l in open(RES + 'root/usr/share/5gmodem/operator-brands.list', encoding='utf8'):
    if l[0] == '#' or '|' not in l: continue
    icon, names, nets = l.strip().split('|')[:3]
    for n in names.split(','): alias.setdefault(norm_name(n), icon)
    for n in nets.split(): put(n, icon)
OWN = {'china-mobile': '46000 46002 46004 46007 46008 46013 45412 45413 45430', 'china-unicom': '46001 46006 46009 46010 45407', 'china-telecom': '46003 46005 46011 46012 45431 45502 45507',
       'china-broadnet': '46015', 'smartone': '45406 45415 45417 45500 45506', 'three': '45403 45404 45405 45414 45503 45505 23420 27202 23205 23210 24002', 'ctm': '45501 45504',
       'chunghwa-telecom': '46611 46692', 'softbank': '44000 44001 44020 44021', 'rakuten-mobile': '44011', 'sk-telecom': '45005', 'kt': '45002 45004 45008', 'lg-uplus': '45006',
       'csl': '45400 45402 45410 45416 45418 45419 45420', 'starhub': '52505 52506 52508', 'meo': '26806 26880', 'nos': '26803 26893',
       'singtel': '52501 52502 52507', 'm1': '52503', 'maxis': '50212 50217', 'true': '52004 52000', 'viettel': '45204 45206', 'vinaphone': '45202', 'mobifone': '45201',
       'telkomsel': '51010', 'xl': '51011', 'axis': '51008', 'smartfren': '51009 51028', 'im3': '51001 51021', 'tri': '51089', 'swisscom': '22801', 'sunrise': '22802', 'iliad': '22250', 'windtre': '22288 22299',
       'proximus': '20601', 'kpn': '20408', 'odido': '20416 20420', 'vodafone': '20404 22210 26801 21670 20205 23003 27201 27402', 'o2-de': '26203 26207 26208 26211 23410 23002', 'orange': '20610 22610 23101 27099 42501',
       'tmobile': '20416 21630 23001 23102 23203', 'telia': '24001 24405 24491 24801 24602', 'tele2': '24007 24603 24702 24803', 'telenor': '24008 24201 23801', 'tim': '22201', 'megafon': '25002', 'mts': '25001', 'beeline': '25099 25028', 't2': '25020', 'yota': '25011',
       'kyivstar': '25503', 'lifecell': '25506', 'du': '42403', 'eand': '42402', 'stc': '42001', 'mobily': '42003', 'omantel': '42202', 'ooredoo': '42203 42701 41903', 'batelco': '42601', 'pelephone': '42503',
       '2degrees': '53024', 'one-nz': '53001', 'grameenphone': '47001', 'banglalink': '47003', 'dialog': '41302', 'mobitel': '41301', 'ncell': '42902', 'unitel-mongolia': '42888', 'mobicom': '42899', 'metfone': '45608 45609', 'smart-axiata': '45606',
       'personal': '72234', 'claro': '72231 73003 73212', 'movistar': '72207 73001 73212', 'tigo': '73211 73203', 'yettel': '21601 28405 22001', 'vivacom': '28403', 'nova': '27411', 'uscellular': '311580'}
for icon, nets in OWN.items():
    for n in nets.split(): put(n, icon, icon != 'claro' and icon != 'movistar')
for l in open(RES + 'root/usr/share/5gmodem/mccmnc.dat', encoding='utf8', errors='replace'):      # the same brand in other countries, by exact name
    t = l.strip().split(';')
    if len(t) < 3 or not re.fullmatch('[0-9]{5,6}', t[0]): continue
    for n in re.split(r'\s*/\s*', t[2]):
        i = alias.get(norm_name(n))
        if i and i not in ('smartph', 'telkomza', 'telkomke', 'three', 'vi', 'plus', 'play', 'boost', 'jazz', 'globe', 'rain', 'metro', 'ultra', 'spectrum', 'visible', 'simple', 'we', 'yas', 'glo', 'inwi', 'freefr', 'vivo', 'virginplus', 'belong', 'consumer', 'total'): put(t[0], i)
with open(OUT + '/codes.txt', 'w') as f:
    f.write('# MCC MNC icon. From luci-app-5gmodem (GPL-3.0), with additions. See LICENSES.txt\n')
    for (a, b), i in sorted(code.items()): f.write(f'{a} {b} {i}\n')
used = set(code.values()); print('codes', len(code), 'icons with a code', len(used), 'without', sorted(have - used))
for n in have - used:
    for f in glob.glob(f'{OUT}/{n}.png') + glob.glob(f'{OUT}/{n}-d.png'): os.remove(f)          # nothing on the air is called that
open(OUT + '/LICENSES.txt', 'w').write('Operator icons. The marks are trademarks of their owners and are used only to identify the network.\n\n'
  'Artwork and network codes from https://github.com/fildunsky/luci-app-5gmodem (GPL-3.0, text in GPL-3.0.txt),\nre-cut to one size by tools/make_logos.py: white grounds made transparent,\nand a lighter copy (-d) of dark marks for dark grounds.\n\n'
  'csl starhub meo nos rogers telenor telstra telus: https://github.com/camaraproject/camara-landscape\n\n'
  'smartone ctm singtel m1 softbank and other tiles not in those sets: https://github.com/AlecDusheck/carrier-explode\n\n' + open(M + '/LICENSE').read())
shutil.copy(RES + 'LICENSE', OUT + '/GPL-3.0.txt')
print(len(svgs), 'icons', sum(os.path.getsize(f) for f in glob.glob(OUT + '/*.png')) // 1024, 'KB')
