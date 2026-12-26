"""网页后台的运营商图标：admin/www/op-名字.png（用到哪个才去读哪个）和 logos.js（网络号 → 图标，没有图标的网络号 → 名字，图标的宽高比、有没有深色背景用的那份、能不能印成一种颜色）。make_ui.py 会调用"""
import glob, json, os, shutil, struct
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); LG, WWW = HERE + '/logos/', HERE + '/../admin/www/'
def write():
    for f in glob.glob(WWW + 'op-*.png'): os.remove(f)
    size, one = {}, {}
    for f in sorted(glob.glob(LG + '*.png')):
        n = os.path.basename(f)[:-4]; w, h = struct.unpack('>II', open(f, 'rb').read(24)[16:]); size[n] = round(w / h, 2); shutil.copy(f, WWW + 'op-' + n + '.png')
        a = Image.open(f).convert('RGBA').getchannel('A').histogram(); one[n] = int(sum(a[128:]) < .6 * sum(a))     # 没有自带的色块，压成一种颜色还认得出
    net = {f'{a} {b}': n for a, b, n in (l.split() for l in open(LG + 'codes.txt') if l[0] != '#')}
    name = {f'{a} {b}': n.strip() for a, b, n in (l.split(' ', 2) for l in open(LG + 'names.txt') if l[0] != '#')}
    open(WWW + 'logos.js', 'w').write('/* 由 tools/admin_logos.py 生成。图标的来源和许可证见 licenses/operator-logos.txt */\nconst OPL=' + json.dumps({n: [r, int(n + '-d' in size), one[n]] for n, r in size.items() if not n.endswith('-d')}, separators=(',', ':')) + ',OPNET=' + json.dumps(net, separators=(',', ':')) + ',OPNAME=' + json.dumps(name, separators=(',', ':')) + ';\n')
if __name__ == '__main__': write()
