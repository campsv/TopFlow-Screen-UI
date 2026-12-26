#!/usr/bin/env python3
"""屏幕的玻璃风格用的四张壁纸（320x480，柔和的色块）。   make_wallpapers.py 输出目录"""
import sys, os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
W, H = 320, 480
SETS = [   # 底色，色块 (x, y, 半径, 颜色)
    ((10, 14, 40), [(40, 60, 150, (40, 70, 220)), (300, 170, 140, (130, 60, 210)), (60, 360, 160, (10, 150, 170)), (290, 450, 130, (200, 70, 140))]),
    ((4, 24, 28), [(260, 40, 160, (20, 160, 120)), (30, 220, 150, (30, 110, 200)), (280, 380, 170, (40, 190, 150)), (40, 470, 120, (90, 60, 190))]),
    ((34, 12, 30), [(60, 40, 160, (240, 110, 70)), (300, 230, 150, (210, 50, 110)), (40, 400, 170, (120, 40, 160)), (300, 470, 120, (250, 160, 80))]),
    ((18, 19, 22), [(80, 80, 170, (70, 74, 86)), (290, 260, 150, (46, 50, 60)), (60, 430, 160, (88, 90, 100))]),
]
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
for i, (base, blobs) in enumerate(SETS, 1):
    im = Image.new('RGB', (W, H), base); d = ImageDraw.Draw(im)
    for x, y, r, c in blobs: d.ellipse((x - r, y - r, x + r, y + r), fill=c)
    im = im.filter(ImageFilter.GaussianBlur(60))
    a = np.asarray(im).astype(np.int16) + np.random.default_rng(i).integers(-3, 4, (H, W, 3), dtype=np.int16)   # 一点颗粒，免得出色带
    Image.fromarray(np.clip(a, 0, 255).astype('uint8')).save(f'{out}/{i}.jpg', quality=92)
