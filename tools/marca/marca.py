#!/usr/bin/env python3
# TotalChatron by DarthPoti - icono, logo y portada (norma gama Tron: TOTALCHA claro, TRON azul)
# Uso: python3 tools/marca/marca.py <carpeta salida>   (fuentes en data/fonts)
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter
OUT = sys.argv[1]; os.makedirs(OUT, exist_ok=True)
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..')
OSW = os.path.join(ROOT, 'data/fonts/Oswald-Bold.ttf')
MONO = os.path.join(ROOT, 'data/fonts/ShareTechMono-Regular.ttf')
BG, RED, BLUE, LIGHT, GREY, INK = (17, 22, 29), (207, 70, 85), (62, 143, 214), (230, 235, 240), (125, 136, 150), (26, 33, 43)

def bubble(d, box, color, tail_left, w):
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, radius=int((y1 - y0) * 0.28), outline=color, width=w)
    tx = x0 + (x1 - x0) * (0.22 if tail_left else 0.78)
    s = (y1 - y0) * 0.22
    pts = [(tx - s * 0.5, y1 - w), (tx + (s * 0.5 if tail_left else -s * 0.5) + (-s if not tail_left else 0) * 0, y1 + s), (tx + s * 0.5, y1 - w)]
    d.polygon(pts, fill=color)

def icon(size=1024):
    S = 4; N = size * S
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, N - 1, N - 1), radius=int(N * 0.2), fill=BG + (255,))
    d.rounded_rectangle((int(N * .03),) * 2 + (int(N * .97),) * 2, radius=int(N * .18), outline=(40, 49, 61, 255), width=int(N * .012))
    w = int(N * 0.045)
    # burbuja roja detras (arriba izq.) y azul delante (abajo dcha.): varias redes en un chat
    bubble(d, (int(N * .16), int(N * .2), int(N * .66), int(N * .52)), RED + (255,), True, w)
    d.rounded_rectangle((int(N * .32), int(N * .42), int(N * .86), int(N * .76)), radius=int(N * .095), fill=BG + (255,))
    bubble(d, (int(N * .32), int(N * .42), int(N * .86), int(N * .76)), BLUE + (255,), False, w)
    # lineas de texto dentro de la azul
    for i, (a, b) in enumerate([(.41, .77), (.41, .66)]):
        y = int(N * (.535 + i * .095))
        d.rounded_rectangle((int(N * a), y, int(N * b), y + int(N * .035)), radius=int(N * .017), fill=LIGHT + (255,))
    for i, x in enumerate([.27, .36, .45]):
        r = int(N * .028); cx, cy = int(N * x), int(N * .36)
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=RED + (255,))
    return im.resize((size, size), Image.LANCZOS)

def name(d, xy, h, first=LIGHT, sp=0.04):
    f = ImageFont.truetype(OSW, h)
    x, y = xy
    for text, col in (('TOTALCHA', first), ('TRON', BLUE)):
        for c in text:
            d.text((x, y), c, font=f, fill=col); x += d.textlength(c, font=f) + h * sp
    return x

ic = icon(1024); ic.save(f'{OUT}/totalchatron-icono-1024.png')
ic.resize((512, 512), Image.LANCZOS).save(f'{OUT}/totalchatron-logo-512.png')
ic.save(f'{OUT}/totalchatron.ico', sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])

# portada 1280x640
W, H = 1280, 640
im = Image.new('RGB', (W, H), BG); d = ImageDraw.Draw(im)
for x in range(0, W, 40): d.line((x, 0, x, H), fill=(22, 28, 36))
for y in range(0, H, 40): d.line((0, y, W, y), fill=(22, 28, 36))
im.paste(ic.resize((300, 300), Image.LANCZOS), (110, 150), ic.resize((300, 300), Image.LANCZOS))
name(d, (460, 190), 96)
fm = ImageFont.truetype(MONO, 28)
d.text((466, 345), 'MULTICHAT NATIVO PARA OBS', font=fm, fill=GREY)
d.text((466, 385), 'TWITCH · KICK · YOUTUBE · TIKTOK · STARVIOS', font=fm, fill=GREY)
d.text((466, 435), 'by DarthPoti', font=ImageFont.truetype(MONO, 38), fill=LIGHT)
d.rectangle((0, H - 10, W // 2, H), fill=RED); d.rectangle((W // 2, H - 10, W, H), fill=BLUE)
im.save(f'{OUT}/totalchatron-social-1280x640.png')

# logo horizontal (cabecera del panel / README), fondo transparente
im = Image.new('RGBA', (1200, 260), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
im.paste(ic.resize((220, 220), Image.LANCZOS), (20, 20), ic.resize((220, 220), Image.LANCZOS))
x = name(d, (270, 30), 150)
im.crop((0, 0, int(x) + 20, 260)).save(f'{OUT}/totalchatron-logo.png')
print('listo', OUT)
