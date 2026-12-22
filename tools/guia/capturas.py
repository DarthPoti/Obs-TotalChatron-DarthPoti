#!/usr/bin/env python3
# TotalChatron by DarthPoti - imagenes de la guia a partir de capturas reales
# del panel en OBS (xvfb, env TOTALCHATRON_ABRIR_PANEL + TOTALCHATRON_PESTANA=0..7 -> tabN.png;
# OBS en el idioma de la guia: Language= en global.ini).
# Uso: python3 capturas.py <carpeta con capturas> <data/guia/xx>
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
import sys, os
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..')
W, H, BG = 1120, 520, (17, 22, 29)
os.makedirs(out, exist_ok=True)

def fit(img, box=None):
    if box:
        img = img.crop(box)
    img = img.convert('RGB')
    img.thumbnail((W - 40, H - 40), Image.LANCZOS)
    c = Image.new('RGB', (W, H), BG)
    c.paste(img, ((W - img.width) // 2, (H - img.height) // 2))
    c.paste((207, 70, 85), (0, H - 6, W // 2, H))
    c.paste((62, 143, 214), (W // 2, H - 6, W, H))
    return c.quantize(256)

logo = Image.open(os.path.join(ROOT, 'assets/totalchatron-social-1280x640.png'))
for n in ('paso-1', 'paso-9', 'novedades'):
    fit(logo).save(f'{out}/{n}.png')
tab = lambda i: Image.open(f'{src}/tab{i}.png')
fit(tab(3), (0, 0, 1280, 800)).save(f'{out}/paso-2.png')
# paso 3 (Starvios): Plataformas con una fila de Starvios -> tab3-starvios.png
fit(Image.open(f'{src}/tab3-starvios.png'), (0, 0, 1280, 800)).save(f'{out}/paso-3.png')
fit(tab(0), (0, 0, 1280, 800)).save(f'{out}/paso-4.png')
fit(tab(2), (0, 0, 1280, 800)).save(f'{out}/paso-5.png')
fit(tab(4), (0, 0, 1280, 800)).save(f'{out}/paso-6.png')
fit(tab(5), (0, 0, 1280, 800)).save(f'{out}/paso-7.png')
# paso 8 (encuestas y chat flotante): pestana Encuesta con una encuesta abierta
# (TOTALCHATRON_PESTANA=7 + TOTALCHATRON_ENCUESTA) -> tab7.png
fit(tab(7), (0, 0, 1280, 800)).save(f'{out}/paso-8.png')
print('listo', out)
