#!/usr/bin/env python3
# Gama Tron by DarthPoti - imágenes del instalador NSIS comunes a TODOS los plugins (V1.0, 2026-12-10)
# Bienvenida oscura 164x314 y cabecera blanca 150x57, Oswald + Share Tech Mono, nombre por tramos de color.
# NORMA gama Tron: primera parte clara (en fondo blanco, tinta oscura), «TRON» azul #3e8fd6; sufijo FX en rojo #cf4655.
# Uso: python3 instalador_gama_tron.py <carpeta fuentes> <icono png 1024> <carpeta salida> PARTE1 TRON [SUFIJO]
#   ej.: ... MOVE TRON      ·   ... EFECTO TRON FX
import sys, os
from PIL import Image, ImageDraw, ImageFont
FONTS, ICON, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
NAME = sys.argv[4:]
BG, RED, BLUE, LIGHT, GREY, INK = '#11161d', '#cf4655', '#3e8fd6', '#e6ebf0', '#7d8896', '#1a212b'
OSW = os.path.join(FONTS, 'TK3_WkUHHAIjg75cFRf3bXL8LICs1xZogUE.ttf')
MONO = os.path.join(FONTS, 'J7aHnp1uDWRBEqV98dVQztYldFc7pA.ttf')
S = 4
def parts(ink):
    cols = [ink, BLUE, RED]
    return [(t, cols[min(i, 2)]) for i, t in enumerate(NAME)]
def width(d, ps, font, sp):
    t = ''.join(p for p, _ in ps); return sum(d.textlength(c, font=font) for c in t) + sp * (len(t) - 1)
def spaced(d, xy, ps, font, sp, center=None):
    x, y = xy
    if center is not None: x = center - width(d, ps, font, sp) / 2
    for text, fill in ps:
        for c in text:
            d.text((x, y), c, font=font, fill=fill); x += d.textlength(c, font=font) + sp
def fit(d, ps, size, maxw, sp):
    while size > 8:
        f = ImageFont.truetype(OSW, size * S)
        if width(d, ps, f, sp * S) <= maxw * S: return f, size
        size -= 0.5
    return ImageFont.truetype(OSW, size * S), size
icon = Image.open(ICON).convert('RGBA')
os.makedirs(OUT, exist_ok=True)
# bienvenida
W, H = 164 * S, 314 * S
im = Image.new('RGB', (W, H), BG)
ic = icon.resize((118 * S, 118 * S), Image.LANCZOS); im.paste(ic, ((W - ic.width) // 2, 46 * S), ic)
d = ImageDraw.Draw(im)
f, sz = fit(d, parts(LIGHT), 25, 144, 1.5)
spaced(d, (0, (196 + (25 - sz) * 0.8) * S), parts(LIGHT), f, 1.5 * S, W / 2)
spaced(d, (0, 232 * S), [('BY DARTHPOTI', GREY)], ImageFont.truetype(MONO, 9 * S), 2 * S, W / 2)
d.rectangle([0, H - 8 * S, W // 2, H], fill=RED); d.rectangle([W // 2, H - 8 * S, W, H], fill=BLUE)
im.resize((164, 314), Image.LANCZOS).save(os.path.join(OUT, 'instalador-bienvenida.bmp'))
# cabecera
W, H = 150 * S, 57 * S
im = Image.new('RGB', (W, H), 'white')
ic = icon.resize((38 * S, 38 * S), Image.LANCZOS); im.paste(ic, (8 * S, (H - ic.height) // 2), ic)
d = ImageDraw.Draw(im)
f, sz = fit(d, parts(INK), 15, 92, 1)
spaced(d, (52 * S, (15 + (15 - sz) * 0.7) * S), parts(INK), f, 1 * S)
spaced(d, (52 * S, 37 * S), [('// OBS PLUGIN · BY DARTHPOTI', GREY)], ImageFont.truetype(MONO, 4.3 * S), 0.3 * S)
im.resize((150, 57), Image.LANCZOS).save(os.path.join(OUT, 'instalador-cabecera.bmp'))
print('ok', ''.join(NAME))
